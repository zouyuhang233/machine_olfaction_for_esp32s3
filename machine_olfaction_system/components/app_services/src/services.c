#include "services.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app_settings.h"
#include "bme690.h"
#include "driver/uart.h"
#include "i2c_bus.h"
#include "mq137.h"
#include "scd41.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "settings_store.h"
#include "ble_debug.h"
#include "board_pins.h"
#include "cloud_relay.h"
#include "cmd.h"
#include "wifi_station.h"

static const char *TAG = "services";

#define SENSOR_RETRY_MS      10000
#define SENSOR_TASK_STACK    6144
#define SENSOR_TASK_PRIO     5
#define AUX_TASK_STACK       4096
#define AUX_TASK_PRIO        4

/* 当前阶段仅启用 BME690 + SCD41；MQ-137 暂不启用，保持 GPIO21 加热关闭。 */
#ifndef APP_ENABLE_MQ137
#define APP_ENABLE_MQ137     0
#endif

#define SU03T_UART_PORT      UART_NUM_1
#define SU03T_UART_TX_GPIO   15
#define SU03T_UART_RX_GPIO   16
#define SU03T_UART_BAUD      9600
#define SU03T_TX_GAP_MS      80
#define AUDIO_TASK_STACK     3072
#define AUDIO_TASK_PRIO      3

typedef struct {
    sensor_data_t data;
    int64_t sample_us;
} sensor_cache_t;

static sensor_cache_t s_sensor_cache;
static SemaphoreHandle_t s_sensor_lock;
static SemaphoreHandle_t s_aux_lock;
static aux_gas_data_t s_aux_cache;

typedef struct {
    const char *name;
    uint32_t period_ms;
    uint8_t step_count;
    uint8_t primary_step;
    bme690_heater_step_t steps[BME690_TM_MAX_STEPS];
} heater_profile_desc_t;

static const heater_profile_desc_t s_heater_profiles[HEATER_PROFILE_COUNT] = {
    [HEATER_PROFILE_TM_4STEP] = {
        .name = "tm_4step_200_260_320_380",
        .period_ms = 1000,
        .step_count = 4,
        .primary_step = 2, /* 320°C 主通道，兼容旧 300°C 量级 */
        .steps = {
            {200, 150},
            {260, 150},
            {320, 150},
            {380, 150},
        },
    },
    [HEATER_PROFILE_TM_6STEP] = {
        .name = "tm_6step_180_220_260_300_340_380",
        .period_ms = 1500,
        .step_count = 6,
        .primary_step = 3, /* 300°C 主通道 */
        .steps = {
            {180, 150},
            {220, 150},
            {260, 150},
            {300, 150},
            {340, 150},
            {380, 150},
        },
    },
    [HEATER_PROFILE_FIXED_300] = {
        .name = "fixed_300c_100ms",
        .period_ms = 1000,
        .step_count = 1,
        .primary_step = 0,
        .steps = {
            {BME690_DEFAULT_HEATER_TEMP_C, BME690_DEFAULT_HEATER_DURATION_MS},
        },
    },
};

static const heater_profile_desc_t *heater_profile_desc(uint8_t profile_id)
{
    if (profile_id >= HEATER_PROFILE_COUNT) {
        profile_id = HEATER_PROFILE_TM_4STEP;
    }
    return &s_heater_profiles[profile_id];
}

static QueueHandle_t s_audio_queue;
static bool s_audio_ready;
static const uint8_t s_audio_msgno[AUDIO_PROMPT_COUNT] = {1, 2, 3, 4, 5, 6, 7, 8, 9};

static void audio_init(void);

#define HISTORY_MAGIC 0x48495355U
#define HISTORY_NVS_NAMESPACE "olf_history"
#define HISTORY_NVS_KEY "records"

typedef struct {
    uint32_t magic;
    uint16_t head;
    uint16_t count;
    uint32_t next_sequence;
    history_record_t records[HISTORY_MAX_RECORDS];
} history_blob_t;

static history_blob_t s_history;
static SemaphoreHandle_t s_history_lock;
static nvs_handle_t s_history_nvs;
static bool s_history_nvs_open;

static void history_save(void)
{
    if (!s_history_nvs_open) return;
    nvs_set_blob(s_history_nvs, HISTORY_NVS_KEY, &s_history, sizeof(s_history));
    nvs_commit(s_history_nvs);
}

static void history_init(void)
{
    s_history_lock = xSemaphoreCreateMutex();
    memset(&s_history, 0, sizeof(s_history));
    s_history.magic = HISTORY_MAGIC;

    esp_err_t err = nvs_open(HISTORY_NVS_NAMESPACE, NVS_READWRITE, &s_history_nvs);
    if (err == ESP_OK) {
        s_history_nvs_open = true;
        size_t length = sizeof(s_history);
        history_blob_t stored;
        if (nvs_get_blob(s_history_nvs, HISTORY_NVS_KEY, &stored, &length) == ESP_OK &&
            length == sizeof(stored) && stored.magic == HISTORY_MAGIC &&
            stored.count <= HISTORY_MAX_RECORDS && stored.head < HISTORY_MAX_RECORDS) {
            s_history = stored;
        }
    } else {
        ESP_LOGW(TAG, "历史记录 NVS 打开失败: %s", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "历史记录已加载: %u 条", (unsigned)s_history.count);
}

bool history_capture_current(void)
{
    sensor_data_t d;
    sensor_get(&d);
    if (s_history_lock == NULL) return false;

    aux_gas_data_t aux;
    aux_gas_get(&aux);

    if (xSemaphoreTake(s_history_lock, pdMS_TO_TICKS(200)) != pdTRUE) return false;
    history_record_t *rec = &s_history.records[s_history.head];
    memset(rec, 0, sizeof(*rec));
    rec->sequence = ++s_history.next_sequence;
    uint32_t sequence = rec->sequence;
    rec->temp_c = d.temp;
    rec->humi_pct = d.humi;
    rec->pressure_hpa = d.press;
    rec->rs_kohm = d.rs;
    rec->co2_ppm = (aux.scd41.present && aux.scd41.valid) ? aux.scd41.co2_ppm : 0;
    rec->valid = d.valid;
    rec->gas_valid = d.gas_valid;
    rec->co2_valid = (aux.scd41.present && aux.scd41.valid);
    s_history.head = (uint16_t)((s_history.head + 1U) % HISTORY_MAX_RECORDS);
    if (s_history.count < HISTORY_MAX_RECORDS) s_history.count++;
    history_save();
    uint16_t count = s_history.count;
    xSemaphoreGive(s_history_lock);
    ESP_LOGI(TAG, "历史记录新增: #%lu，共 %u 条",
             (unsigned long)sequence, (unsigned)count);
    return true;
}

int history_count(void)
{
    if (s_history_lock == NULL) return 0;
    if (xSemaphoreTake(s_history_lock, pdMS_TO_TICKS(100)) != pdTRUE) return 0;
    int count = s_history.count;
    xSemaphoreGive(s_history_lock);
    return count;
}

bool history_get(int newest_index, history_record_t *out)
{
    if (out == NULL || newest_index < 0 || s_history_lock == NULL) return false;
    if (xSemaphoreTake(s_history_lock, pdMS_TO_TICKS(100)) != pdTRUE) return false;
    bool ok = newest_index < s_history.count;
    if (ok) {
        uint16_t pos = (uint16_t)((s_history.head + HISTORY_MAX_RECORDS - 1U - (uint16_t)newest_index) % HISTORY_MAX_RECORDS);
        *out = s_history.records[pos];
    }
    xSemaphoreGive(s_history_lock);
    return ok;
}

static void sensor_cache_reset(void)
{
    memset(&s_sensor_cache, 0, sizeof(s_sensor_cache));
    s_sensor_cache.data.tvoc = NAN;
    s_sensor_cache.data.eco2 = NAN;
    s_sensor_cache.data.temp = NAN;
    s_sensor_cache.data.humi = NAN;
    s_sensor_cache.data.press = NAN;
    s_sensor_cache.data.rs = NAN;
    s_sensor_cache.data.present = false;
    s_sensor_cache.data.valid = false;
    s_sensor_cache.data.gas_valid = false;
    s_sensor_cache.data.heat_stable = false;
    s_sensor_cache.data.age_ms = UINT32_MAX;
}

static void sensor_cache_store(const bme690_sample_t *sample)
{
    if (sample == NULL || s_sensor_lock == NULL) {
        return;
    }

    if (xSemaphoreTake(s_sensor_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }

    sensor_data_t *d = &s_sensor_cache.data;
    d->tvoc = NAN;
    d->eco2 = NAN;
    d->temp = sample->valid ? sample->temperature_c : NAN;
    d->humi = sample->valid ? sample->humidity_pct : NAN;
    d->press = sample->valid ? sample->pressure_hpa : NAN;
    d->rs = (sample->valid && sample->gas_valid &&
             isfinite(sample->gas_resistance_ohm))
                ? sample->gas_resistance_ohm / 1000.0f
                : NAN;
    d->present = true;
    d->valid = sample->valid;
    d->gas_valid = sample->gas_valid;
    d->heat_stable = sample->heat_stable;
    d->chip_id = sample->chip_id;
    d->variant_id = sample->variant_id;
    d->heater_profile = sensor_heater_profile();
    d->tm_step_count = 0;
    d->age_ms = 0;
    d->sample_count++;
    s_sensor_cache.sample_us = sample->timestamp_us;

    xSemaphoreGive(s_sensor_lock);
}

static void sensor_cache_store_tm(uint8_t profile_id, const bme690_tm_sample_t *tm)
{
    if (tm == NULL || s_sensor_lock == NULL) {
        return;
    }
    if (xSemaphoreTake(s_sensor_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }

    const bme690_sample_t *sample = &tm->env;
    sensor_data_t *d = &s_sensor_cache.data;
    d->tvoc = NAN;
    d->eco2 = NAN;
    d->temp = sample->valid ? sample->temperature_c : NAN;
    d->humi = sample->valid ? sample->humidity_pct : NAN;
    d->press = sample->valid ? sample->pressure_hpa : NAN;
    d->rs = (sample->valid && sample->gas_valid &&
             isfinite(sample->gas_resistance_ohm))
                ? sample->gas_resistance_ohm / 1000.0f
                : NAN;
    d->present = true;
    d->valid = sample->valid;
    d->gas_valid = sample->gas_valid;
    d->heat_stable = sample->heat_stable;
    d->chip_id = sample->chip_id;
    d->variant_id = sample->variant_id;
    d->heater_profile = profile_id < HEATER_PROFILE_COUNT ? profile_id : HEATER_PROFILE_TM_4STEP;
    if (tm->step_count > 1 && tm->step_count <= SENSOR_TM_MAX_STEPS) {
        d->tm_step_count = tm->step_count;
        for (uint8_t i = 0; i < tm->step_count; ++i) {
            d->tm_steps[i].temp_c = tm->steps[i].temp_c;
            d->tm_steps[i].dur_ms = tm->steps[i].dur_ms;
            d->tm_steps[i].rs_kohm = tm->steps[i].gas_kohm;
            d->tm_steps[i].ok = tm->steps[i].gas_valid && tm->steps[i].heat_stable;
        }
    } else {
        d->tm_step_count = 0;
    }
    d->age_ms = 0;
    d->sample_count++;
    s_sensor_cache.sample_us = sample->timestamp_us;

    xSemaphoreGive(s_sensor_lock);
}

static void sensor_cache_mark_failed(bool present)
{
    if (s_sensor_lock == NULL) {
        return;
    }
    if (xSemaphoreTake(s_sensor_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }

    sensor_data_t *d = &s_sensor_cache.data;
    d->present = present;
    d->valid = false;
    d->gas_valid = false;
    d->heat_stable = false;
    d->temp = NAN;
    d->humi = NAN;
    d->press = NAN;
    d->rs = NAN;
    d->chip_id = bme690_chip_id();
    d->variant_id = bme690_variant_id();
    d->age_ms = s_sensor_cache.sample_us == 0
                    ? UINT32_MAX
                    : (uint32_t)((esp_timer_get_time() - s_sensor_cache.sample_us) / 1000);

    xSemaphoreGive(s_sensor_lock);
}


size_t services_format_sensor_json(char *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return 0;
    }

    sensor_data_t d;
    sensor_get(&d);

    aux_gas_data_t aux;
    aux_gas_get(&aux);

    char temp[24], humi[24], press[24], rs[24];
    char co2[24], scd_temp[24], scd_humi[24];

    if (d.valid && isfinite(d.temp)) snprintf(temp, sizeof(temp), "%.2f", d.temp);
    else strcpy(temp, "null");
    if (d.valid && isfinite(d.humi)) snprintf(humi, sizeof(humi), "%.2f", d.humi);
    else strcpy(humi, "null");
    if (d.valid && isfinite(d.press)) snprintf(press, sizeof(press), "%.2f", d.press);
    else strcpy(press, "null");
    if (d.gas_valid && isfinite(d.rs)) snprintf(rs, sizeof(rs), "%.2f", d.rs);
    else strcpy(rs, "null");

    if (aux.scd41.present && aux.scd41.valid) {
        snprintf(co2, sizeof(co2), "%u", (unsigned)aux.scd41.co2_ppm);
        if (isfinite(aux.scd41.temperature_c)) snprintf(scd_temp, sizeof(scd_temp), "%.2f", aux.scd41.temperature_c);
        else strcpy(scd_temp, "null");
        if (isfinite(aux.scd41.humidity_pct)) snprintf(scd_humi, sizeof(scd_humi), "%.2f", aux.scd41.humidity_pct);
        else strcpy(scd_humi, "null");
    } else {
        strcpy(co2, "null");
        strcpy(scd_temp, "null");
        strcpy(scd_humi, "null");
    }

    char tm_buf[360];
    if (d.valid && d.tm_step_count > 1 && d.tm_step_count <= SENSOR_TM_MAX_STEPS) {
        size_t pos = 0;
        tm_buf[pos++] = '[';
        for (uint8_t i = 0; i < d.tm_step_count; ++i) {
            char rs_s[20];
            if (isfinite(d.tm_steps[i].rs_kohm)) {
                snprintf(rs_s, sizeof(rs_s), "%.2f", d.tm_steps[i].rs_kohm);
            } else {
                strcpy(rs_s, "null");
            }
            int n = snprintf(tm_buf + pos, sizeof(tm_buf) - pos,
                             "%s{\"t\":%u,\"d\":%u,\"rs\":%s,\"ok\":%u}",
                             i > 0 ? "," : "",
                             (unsigned)d.tm_steps[i].temp_c,
                             (unsigned)d.tm_steps[i].dur_ms,
                             rs_s,
                             d.tm_steps[i].ok ? 1U : 0U);
            if (n < 0 || pos + (size_t)n >= sizeof(tm_buf) - 2) {
                strcpy(tm_buf, "null");
                pos = 0;
                break;
            }
            pos += (size_t)n;
        }
        if (pos > 0) {
            tm_buf[pos++] = ']';
            tm_buf[pos] = '\0';
        }
    } else {
        strcpy(tm_buf, "null");
    }

    const char *profile_name = sensor_heater_profile_name(d.heater_profile);

    int written = snprintf(
        buf, len,
        "{\"type\":\"sensor\",\"ms\":%lld,\"temp_c\":%s,\"humidity_pct\":%s,"
        "\"pressure_hpa\":%s,\"gas_kohm\":%s,\"valid\":%s,\"gas_valid\":%s,"
        "\"heat_stable\":%s,\"present\":%s,\"chip_id\":%u,\"variant_id\":%u,\"sample\":%lu,"
        "\"co2_ppm\":%s,\"scd41_temp_c\":%s,\"scd41_humi_pct\":%s,"
        "\"scd41_present\":%s,\"scd41_valid\":%s,"
        "\"heater_profile\":\"%s\",\"tm_steps\":%s}",
        (long long)(esp_timer_get_time() / 1000), temp, humi, press, rs,
        d.valid ? "true" : "false", d.gas_valid ? "true" : "false",
        d.heat_stable ? "true" : "false", d.present ? "true" : "false",
        (unsigned)d.chip_id, (unsigned)d.variant_id, (unsigned long)d.sample_count,
        co2, scd_temp, scd_humi,
        aux.scd41.present ? "true" : "false",
        (aux.scd41.present && aux.scd41.valid) ? "true" : "false",
        profile_name, tm_buf);

    if (written < 0) {
        buf[0] = '\0';
        return 0;
    }
    return (size_t)written >= len ? (len - 1) : (size_t)written;
}

static void serial_debug_publish_sample(void)
{
    static char json[960];
    if (services_format_sensor_json(json, sizeof(json)) > 0) {
        ESP_LOGI(TAG, "OLF_JSON %s", json);
    }
}

static void sensor_task(void *arg)
{
    (void)arg;
    bool env_logged = false;
    uint32_t good_samples = 0;

    for (;;) {
        const int64_t cycle_start_us = esp_timer_get_time();
        esp_err_t err = bme690_init();
        if (err != ESP_OK) {
            sensor_cache_mark_failed(false);
            ESP_LOGW(TAG, "BME690 初始化失败: %s，%d ms 后重试",
                     esp_err_to_name(err), SENSOR_RETRY_MS);
            vTaskDelay(pdMS_TO_TICKS(SENSOR_RETRY_MS));
            continue;
        }

        if (!env_logged) {
            bme690_sample_t env;
            err = bme690_read_environment(&env);
            if (err == ESP_OK) {
                sensor_cache_store(&env);
                ESP_LOGI(TAG, "BME690 环境自检: %.2f°C, %.2f%%RH, %.2f hPa",
                         env.temperature_c, env.humidity_pct, env.pressure_hpa);
                env_logged = true;
            } else {
                ESP_LOGW(TAG, "BME690 环境自检失败: %s (%d/%s)",
                         esp_err_to_name(err), bme690_last_status(),
                         bme690_status_text(bme690_last_status()));
            }
        }

        const uint8_t profile_id = sensor_heater_profile();
        const heater_profile_desc_t *prof = heater_profile_desc(profile_id);

        bme690_tm_sample_t tm_sample;
        memset(&tm_sample, 0, sizeof(tm_sample));
        err = bme690_read_profile(prof->steps, prof->step_count, prof->primary_step, &tm_sample);
        if (err == ESP_OK) {
            sensor_cache_store_tm(profile_id, &tm_sample);
            good_samples++;
            serial_debug_publish_sample();
            if (good_samples == 1 || (good_samples % 10U) == 0U) {
                const bme690_sample_t *env = &tm_sample.env;
                if (tm_sample.step_count > 1) {
                    char vec[128] = {0};
                    size_t pos = 0;
                    for (uint8_t i = 0; i < tm_sample.step_count; ++i) {
                        int n = snprintf(vec + pos, sizeof(vec) - pos, "%s%uC=%.1f",
                                         i > 0 ? " " : "",
                                         (unsigned)tm_sample.steps[i].temp_c,
                                         tm_sample.steps[i].gas_kohm);
                        if (n < 0 || pos + (size_t)n >= sizeof(vec)) break;
                        pos += (size_t)n;
                    }
                    ESP_LOGI(TAG, "BME690 #%lu [%s]: %.2f°C %.2f%% %.2f hPa TM[%s] kΩ (%s)",
                             (unsigned long)good_samples, prof->name,
                             env->temperature_c, env->humidity_pct, env->pressure_hpa,
                             vec, env->heat_stable ? "all-stable" : "warming");
                } else {
                    ESP_LOGI(TAG, "BME690 #%lu [%s]: %.2f°C %.2f%% %.2f hPa Rs=%.1f kΩ %s",
                             (unsigned long)good_samples, prof->name,
                             env->temperature_c, env->humidity_pct, env->pressure_hpa,
                             isfinite(env->gas_resistance_ohm)
                                 ? env->gas_resistance_ohm / 1000.0f : NAN,
                             env->gas_valid
                                 ? (env->heat_stable ? "gas-valid/heat-stable" : "gas-valid/heat-warming")
                                 : "gas-invalid");
                }
            }
        } else {
            sensor_cache_mark_failed(true);
            ESP_LOGW(TAG, "BME690 采集失败: %s (%d/%s)",
                     esp_err_to_name(err), bme690_last_status(),
                     bme690_status_text(bme690_last_status()));
        }

        /* 补偿本周期多步测量耗时，保留自然冷却间隙并维持策略额定采样周期。 */
        const int64_t elapsed_ms = (esp_timer_get_time() - cycle_start_us) / 1000;
        int32_t wait_ms = (int32_t)prof->period_ms - (int32_t)elapsed_ms;
        if (wait_ms < 80) {
            wait_ms = 80;
        }
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
    }
}

static void aux_cache_refresh(void)
{
    scd41_data_t scd = {0};
    mq137_data_t mq = {0};
    scd41_get(&scd);
#if APP_ENABLE_MQ137
    mq137_get(&mq);
#else
    mq.rs_kohm = NAN;
    mq.last_error = ESP_ERR_NOT_SUPPORTED;
#endif

    if (s_aux_lock == NULL || xSemaphoreTake(s_aux_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    s_aux_cache.scd41 = scd;
    s_aux_cache.mq137 = mq;
    xSemaphoreGive(s_aux_lock);
}

static void aux_sensor_task(void *arg)
{
    (void)arg;
    uint32_t tick = 0;

    for (;;) {
        (void)scd41_poll();
#if APP_ENABLE_MQ137
        (void)mq137_poll();
#endif
        aux_cache_refresh();

        if ((tick++ % 10U) == 0U) {
            scd41_data_t scd = {0};
            scd41_get(&scd);
#if APP_ENABLE_MQ137
            mq137_data_t mq = {0};
            mq137_get(&mq);

            char rs_text[24] = "--";
            if (mq.valid && isfinite(mq.rs_kohm)) {
                snprintf(rs_text, sizeof(rs_text), "%.1f kΩ", mq.rs_kohm);
            }

            const char *mq_state = !mq.ads1115_present ? "N/A" :
                                   (!mq.heater_on ? "OFF" : (mq.valid ? "OK" : "WARM"));
            ESP_LOGI(TAG,
                     "AUX: SCD41=%s CO2=%u ppm | ADS1115=%s MQ137=%s raw=%u V=%.3f Rs=%s heater=%s warmup=%lu ms",
                     scd.present ? (scd.valid ? "OK" : "WAIT") : "N/A",
                     (unsigned)scd.co2_ppm,
                     mq.ads1115_present ? "OK" : "N/A",
                     mq_state,
                     (unsigned)mq.adc_raw,
                     mq.sensor_voltage_v,
                     rs_text,
                     mq.heater_on ? "ON" : "OFF",
                     (unsigned long)mq.warmup_remaining_ms);
#else
            if (scd.present && scd.valid) {
                ESP_LOGI(TAG, "AUX: SCD41=OK CO2=%u ppm T=%.2f°C RH=%.1f%% (MQ137 disabled)",
                         (unsigned)scd.co2_ppm, scd.temperature_c, scd.humidity_pct);
            } else {
                ESP_LOGI(TAG, "AUX: SCD41=%s CO2=-- ppm (MQ137 disabled)",
                         scd.present ? "WAIT" : "N/A");
            }
#endif
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void services_init(void)
{
    sensor_cache_reset();
    esp_err_t i2c_err = i2c_bus_init();
    if (i2c_err != ESP_OK) {
        ESP_LOGE(TAG, "共享 I²C 初始化失败: %s", esp_err_to_name(i2c_err));
    }
    s_sensor_lock = xSemaphoreCreateMutex();
    s_aux_lock = xSemaphoreCreateMutex();
    history_init();
    audio_init();
    cmd_init();
    ble_debug_init();
    ble_debug_set_enabled(settings_get()->ble_enabled);
    if (settings_get()->wifi_enabled) {
        esp_err_t werr = wifi_station_init();
        if (werr != ESP_OK) {
            ESP_LOGW(TAG, "Wi-Fi 初始化失败: %s", esp_err_to_name(werr));
        }
    }
    (void)cloud_relay_init();

    if (s_sensor_lock == NULL) {
        ESP_LOGE(TAG, "传感器缓存互斥锁创建失败");
    } else if (xTaskCreate(sensor_task, "bme690_sensor", SENSOR_TASK_STACK,
                           NULL, SENSOR_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "BME690 采集任务创建失败");
    } else {
        ESP_LOGI(TAG, "BME690 采集任务已启动（每 %d ms 一次 forced 测量）",
                 BME690_SAMPLE_PERIOD_MS);
    }

    if (s_aux_lock == NULL) {
        ESP_LOGE(TAG, "辅助气体缓存互斥锁创建失败");
    } else if (xTaskCreate(aux_sensor_task, "aux_gas", AUX_TASK_STACK,
                           NULL, AUX_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "辅助气体探测任务创建失败");
    } else {
#if APP_ENABLE_MQ137
        ESP_LOGI(TAG, "辅助气体探测任务已启动：SCD41 0x%02X, ADS1115 0x%02X, MQ137 GPIO%d",
                 BOARD_SCD4X_I2C_ADDR, BOARD_ADS1115_I2C_ADDR, BOARD_MQ137_HEATER_GPIO);
#else
        ESP_LOGI(TAG, "辅助气体探测任务已启动：SCD41 0x%02X（MQ-137 暂不启用）",
                 BOARD_SCD4X_I2C_ADDR);
#endif
    }

    ESP_LOGI(TAG, "SU-03T UART1 ready: TX GPIO15, RX GPIO16, 9600 8N1");
}

void services_update(void)
{
}

void sensor_get(sensor_data_t *out)
{
    if (out == NULL) {
        return;
    }

    memset(out, 0, sizeof(*out));
    out->tvoc = NAN;
    out->eco2 = NAN;
    out->temp = NAN;
    out->humi = NAN;
    out->press = NAN;
    out->rs = NAN;
    out->age_ms = UINT32_MAX;

    if (s_sensor_lock == NULL) {
        return;
    }
    if (xSemaphoreTake(s_sensor_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        out->present = bme690_ready();
        return;
    }

    *out = s_sensor_cache.data;
    if (s_sensor_cache.sample_us != 0) {
        out->age_ms = (uint32_t)((esp_timer_get_time() - s_sensor_cache.sample_us) / 1000);
    }
    xSemaphoreGive(s_sensor_lock);
}

const char *sensor_status_text(void)
{
    sensor_data_t d;
    sensor_get(&d);
    if (!d.present) {
        return "BME690 未找到";
    }
    if (!d.valid) {
        return "BME690 读取失败";
    }
    return d.gas_valid ? "BME690 正常" : "BME690 温湿度正常/Rs无效";
}

uint8_t sensor_heater_profile(void)
{
    uint8_t id = settings_get()->heater_profile;
    return id < HEATER_PROFILE_COUNT ? id : HEATER_PROFILE_TM_4STEP;
}

const char *sensor_heater_profile_name(uint8_t profile_id)
{
    return heater_profile_desc(profile_id)->name;
}

bool sensor_set_heater_profile(uint8_t profile_id)
{
    if (profile_id >= HEATER_PROFILE_COUNT) {
        return false;
    }
    app_settings_t *s = settings_get();
    if (s->heater_profile != profile_id) {
        s->heater_profile = profile_id;
        settings_save();
        ESP_LOGI(TAG, "切换 BME690 加热策略: %s", sensor_heater_profile_name(profile_id));
    }
    return true;
}

bool sensor_set_heater_profile_by_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    if (strcmp(name, "tm_4step_200_260_320_380") == 0 ||
        strcmp(name, "tm4") == 0 || strcmp(name, "tm_4step") == 0) {
        return sensor_set_heater_profile(HEATER_PROFILE_TM_4STEP);
    }
    if (strcmp(name, "tm_6step_180_220_260_300_340_380") == 0 ||
        strcmp(name, "tm6") == 0 || strcmp(name, "tm_6step") == 0) {
        return sensor_set_heater_profile(HEATER_PROFILE_TM_6STEP);
    }
    if (strcmp(name, "fixed_300c_100ms") == 0 ||
        strcmp(name, "fixed") == 0 || strcmp(name, "single") == 0) {
        return sensor_set_heater_profile(HEATER_PROFILE_FIXED_300);
    }
    return false;
}

size_t services_format_heater_json(char *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return 0;
    }
    const uint8_t id = sensor_heater_profile();
    const heater_profile_desc_t *prof = heater_profile_desc(id);

    char steps_buf[256];
    size_t pos = 0;
    steps_buf[pos++] = '[';
    for (uint8_t i = 0; i < prof->step_count; ++i) {
        int n = snprintf(steps_buf + pos, sizeof(steps_buf) - pos,
                         "%s{\"t\":%u,\"d\":%u}",
                         i > 0 ? "," : "",
                         (unsigned)prof->steps[i].temp_c,
                         (unsigned)prof->steps[i].dur_ms);
        if (n < 0 || pos + (size_t)n >= sizeof(steps_buf) - 2) {
            break;
        }
        pos += (size_t)n;
    }
    steps_buf[pos++] = ']';
    steps_buf[pos] = '\0';

    int written = snprintf(
        buf, len,
        "{\"type\":\"heater\",\"profile\":\"%s\",\"period_ms\":%lu,"
        "\"primary_step\":%u,\"steps\":%s}",
        prof->name, (unsigned long)prof->period_ms,
        (unsigned)prof->primary_step, steps_buf);
    if (written < 0) {
        buf[0] = '\0';
        return 0;
    }
    return (size_t)written >= len ? (len - 1) : (size_t)written;
}

void aux_gas_get(aux_gas_data_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->scd41.last_error = ESP_ERR_INVALID_STATE;
    out->mq137.last_error = ESP_ERR_INVALID_STATE;
    out->mq137.rs_kohm = NAN;

    if (s_aux_lock == NULL || xSemaphoreTake(s_aux_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    *out = s_aux_cache;
    xSemaphoreGive(s_aux_lock);
}

const char *aux_gas_status_text(void)
{
#if !APP_ENABLE_MQ137
    return scd41_status_text();
#else
    aux_gas_data_t d;
    aux_gas_get(&d);
    if (!d.scd41.present && !d.mq137.ads1115_present) {
        return "辅助气体传感器未接入";
    }
    if (d.scd41.present && d.mq137.ads1115_present) {
        return "SCD41/MQ137 已接入";
    }
    if (d.scd41.present) {
        return "SCD41 已接入/MQ137 未接入";
    }
    return "ADS1115 已接入/SCD41 未接入";
#endif
}

bool net_wifi_enabled(void)
{
    return settings_get()->wifi_enabled;
}

void net_wifi_set_enabled(bool en)
{
    app_settings_t *s = settings_get();
    if (s->wifi_enabled == en) {
        return;
    }
    s->wifi_enabled = en;
    settings_save();
    (void)wifi_station_set_enabled(en);
}

bool net_wifi_connected(void)
{
    return wifi_station_is_connected();
}

const char *net_wifi_status_text(void)
{
    const app_settings_t *s = settings_get();
    if (!s->wifi_enabled) {
        return "已关闭";
    }
    if (wifi_station_is_connected()) {
        return "已连接";
    }
    const char *ssid = wifi_station_ssid();
    return (ssid != NULL && ssid[0] != '\0') ? "连接中" : "未配网";
}

const char *net_wifi_ssid(void)
{
    const char *ssid = wifi_station_ssid();
    return (ssid != NULL && ssid[0] != '\0') ? ssid : "";
}

const char *net_ip(void)
{
    return wifi_station_ip();
}

uint8_t net_wifi_signal(void)
{
    if (!wifi_station_is_connected()) {
        return 0;
    }
    int rssi = wifi_station_rssi();
    if (rssi <= -100) return 0;
    if (rssi >= -50) return 100;
    return (uint8_t)(2 * (rssi + 100));
}

bool net_ble_enabled(void)
{
    return settings_get()->ble_enabled;
}

void net_ble_set_enabled(bool en)
{
    app_settings_t *s = settings_get();
    if (s->ble_enabled == en) {
        return;
    }
    s->ble_enabled = en;
    settings_save();
    ble_debug_set_enabled(en);
}

bool net_ble_connected(void)
{
    return ble_debug_is_connected();
}

const char *net_ble_status_text(void)
{
    const app_settings_t *s = settings_get();
    if (!s->ble_enabled) {
        return "已关闭";
    }
    return net_ble_connected() ? "已连接" : "广播中";
}

const char *net_ble_name(void)
{
    return ble_debug_device_name();
}

bool audio_prompt_enabled(void)
{
    return settings_get()->voice_prompt;
}

void audio_set_prompt_enabled(bool en)
{
    settings_get()->voice_prompt = en;
    settings_save();
}

uint8_t audio_volume(void)
{
    return settings_get()->volume;
}

void audio_set_volume(uint8_t v)
{
    if (v > 100) v = 100;
    settings_get()->volume = v;
    settings_save();
}

/* 队列长度为 8，禁止使用只适用于长度 1 队列的 xQueueOverwrite()。 */
static bool audio_enqueue(uint8_t msgno, bool replace_oldest)
{
    if (!s_audio_ready || s_audio_queue == NULL) return false;
    if (xQueueSend(s_audio_queue, &msgno, 0) == pdTRUE) return true;
    if (!replace_oldest) return false;

    uint8_t discarded = 0;
    (void)xQueueReceive(s_audio_queue, &discarded, 0);
    return xQueueSend(s_audio_queue, &msgno, 0) == pdTRUE;
}

static void audio_tx_task(void *arg)
{
    (void)arg;
    uint8_t msgno;
    for (;;) {
        if (xQueueReceive(s_audio_queue, &msgno, portMAX_DELAY) != pdTRUE) continue;
        const uint8_t frame[] = {0xAA, 0x55, msgno, 0x55, 0xAA};
        int written = uart_write_bytes(SU03T_UART_PORT, frame, sizeof(frame));
        if (written == (int)sizeof(frame)) {
            ESP_LOGI(TAG, "SU-03T frame sent: msg=%u", (unsigned)msgno);
        } else {
            ESP_LOGW(TAG, "SU-03T frame failed: msg=%u written=%d", (unsigned)msgno, written);
        }
        vTaskDelay(pdMS_TO_TICKS(SU03T_TX_GAP_MS));
    }
}

static void audio_init(void)
{
    s_audio_queue = xQueueCreate(8, sizeof(uint8_t));
    if (s_audio_queue == NULL) {
        ESP_LOGE(TAG, "SU-03T queue create failed");
        return;
    }

    const uart_config_t cfg = {
        .baud_rate = SU03T_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_param_config(SU03T_UART_PORT, &cfg);
    if (err == ESP_OK) {
        err = uart_set_pin(SU03T_UART_PORT, SU03T_UART_TX_GPIO, SU03T_UART_RX_GPIO,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err == ESP_OK) {
        err = uart_driver_install(SU03T_UART_PORT, 256, 512, 0, NULL, 0);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SU-03T UART init failed");
        vQueueDelete(s_audio_queue);
        s_audio_queue = NULL;
        return;
    }

    if (xTaskCreate(audio_tx_task, "su03t_audio", AUDIO_TASK_STACK,
                   NULL, AUDIO_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "SU-03T audio task create failed");
        uart_driver_delete(SU03T_UART_PORT);
        vQueueDelete(s_audio_queue);
        s_audio_queue = NULL;
        return;
    }
    s_audio_ready = true;
    ESP_LOGI(TAG, "SU-03T prompts ready on UART1");
}

bool audio_prompt_play(audio_prompt_id_t prompt)
{
    if (!s_audio_ready) return false;
    if ((unsigned)prompt >= (unsigned)AUDIO_PROMPT_COUNT) return false;
    if (prompt != AUDIO_PROMPT_TEST && !audio_prompt_enabled()) return false;
    uint8_t msgno = s_audio_msgno[prompt];
    return audio_enqueue(msgno, true);
}

void audio_play_test(void)
{
    (void)audio_prompt_play(AUDIO_PROMPT_TEST);
}

uint8_t modbus_addr(void)
{
    return settings_get()->modbus_addr;
}

void modbus_set_addr(uint8_t addr)
{
    if (addr < 1) {
        addr = 1;
    }
    if (addr > 247) {
        addr = 247;
    }
    settings_get()->modbus_addr = addr;
    settings_save();
}

uint32_t modbus_baud(void)
{
    return settings_get()->modbus_baud;
}

void modbus_set_baud(uint32_t baud)
{
    settings_get()->modbus_baud = baud;
    settings_save();
}

const char *modbus_status_text(void)
{
    return "从站等待";
}

void services_device_id(char *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return;
    }
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(buf, len, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
