/*
 * services_sim.c -- 业务服务层的 PC 实现
 *
 * 固件的 services.c 会起 FreeRTOS 任务走 I²C 读 BME690；仿真没有硬件，
 * 这里给一份"看起来像真的"的假数据，字段语义与 services.h 完全一致：
 *   - tvoc / eco2 恒为 NAN（BME690 没这两个寄存器，未接 BSEC）
 *   - present / valid / gas_valid 为真，chip_id=0x61、variant_id=0x02
 *   - 温湿度 / 气压 / Rs 用正弦缓变，方便看曲线和数值刷新
 *
 * 网络 / 蓝牙 / 音频 / Modbus 部分与固件 services.c 逐字一致（本来就是模拟实现）。
 */
#include "services.h"
#include "cloud_relay.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_settings.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "settings_store.h"

static const char *TAG = "services_sim";

#define WIFI_CONNECT_MS       1500
#define BLE_CONNECT_MS        1200
#define SIM_SAMPLE_PERIOD_MS  1000

static int64_t s_wifi_on_us;
static int64_t s_ble_on_us;
static int64_t s_last_sample_us;
static uint32_t s_sample_count;

void services_init(void)
{
    s_wifi_on_us = esp_timer_get_time();
    s_ble_on_us = s_wifi_on_us;
    s_last_sample_us = 0;
    s_sample_count = 0;
    ESP_LOGI(TAG, "服务层初始化（仿真：BME690 为假数据，Wi-Fi/BLE/音频/Modbus 同为模拟）");
}

void services_update(void)
{
}

static history_record_t s_history[HISTORY_MAX_RECORDS];
static int s_history_count;
static uint32_t s_history_sequence;

bool history_capture_current(void)
{
    sensor_data_t d;
    sensor_get(&d);
    aux_gas_data_t aux;
    aux_gas_get(&aux);

    history_record_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.sequence = ++s_history_sequence;
    rec.temp_c = d.temp;
    rec.humi_pct = d.humi;
    rec.pressure_hpa = d.press;
    rec.rs_kohm = d.rs;
    rec.co2_ppm = (aux.scd41.present && aux.scd41.valid) ? aux.scd41.co2_ppm : 0;
    rec.valid = d.valid;
    rec.gas_valid = d.gas_valid;
    rec.co2_valid = (aux.scd41.present && aux.scd41.valid);

    if (s_history_count < HISTORY_MAX_RECORDS) {
        s_history[s_history_count++] = rec;
    } else {
        memmove(&s_history[0], &s_history[1], sizeof(s_history[0]) * (HISTORY_MAX_RECORDS - 1));
        s_history[HISTORY_MAX_RECORDS - 1] = rec;
    }

    ESP_LOGI(TAG, "历史记录新增: #%lu，共 %d 条",
             (unsigned long)rec.sequence, s_history_count);
    return true;
}

int history_count(void)
{
    return s_history_count;
}

bool history_get(int newest_index, history_record_t *out)
{
    if (out == NULL || newest_index < 0 || newest_index >= s_history_count) {
        return false;
    }
    *out = s_history[s_history_count - 1 - newest_index];
    return true;
}

void sensor_get(sensor_data_t *out)
{
    if (out == NULL) {
        return;
    }

    const int64_t now = esp_timer_get_time();
    if (s_last_sample_us == 0 ||
        (now - s_last_sample_us) >= (int64_t)SIM_SAMPLE_PERIOD_MS * 1000) {
        s_last_sample_us = now;
        s_sample_count++;
    }

    const float t = (float)(now / 1000000.0);

    memset(out, 0, sizeof(*out));
    out->tvoc = NAN;            /* 未接 BSEC，永远不可用 */
    out->eco2 = NAN;
    out->temp = 25.3f + 0.8f * sinf(t / 17.0f);
    out->humi = 52.0f + 3.0f * sinf(t / 13.0f);
    out->press = 1013.2f + 0.5f * sinf(t / 29.0f);
    out->rs = 85.0f + 12.0f * sinf(t / 5.0f);

    out->present = true;
    out->valid = true;
    out->gas_valid = true;
    out->heat_stable = true;
    out->chip_id = 0x61;
    out->variant_id = 0x02;
    out->sample_count = s_sample_count;
    out->age_ms = (uint32_t)((now - s_last_sample_us) / 1000);
}

const char *sensor_status_text(void)
{
    return "BME690 正常（仿真数据）";
}

void aux_gas_get(aux_gas_data_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    const float t = (float)(esp_timer_get_time() / 1000000.0);
    out->scd41.present = true;
    out->scd41.running = true;
    out->scd41.valid = true;
    out->scd41.co2_ppm = (uint16_t)(520.0f + 45.0f * sinf(t / 19.0f));
    out->scd41.temperature_c = 25.4f;
    out->scd41.humidity_pct = 51.8f;
    out->scd41.last_error = ESP_OK;
    out->mq137.rs_kohm = NAN;
    out->mq137.last_error = ESP_ERR_NOT_SUPPORTED;
}

const char *aux_gas_status_text(void)
{
    return "SCD41 正常（仿真数据）";
}

size_t services_format_sensor_json(char *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return 0;
    }
    buf[0] = '\0';
    return 0;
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
    s_wifi_on_us = esp_timer_get_time();
    settings_save();
}

bool net_wifi_connected(void)
{
    const app_settings_t *s = settings_get();
    if (!s->wifi_enabled) {
        return false;
    }
    return (esp_timer_get_time() - s_wifi_on_us) >= (WIFI_CONNECT_MS * 1000);
}

const char *net_wifi_status_text(void)
{
    const app_settings_t *s = settings_get();
    if (!s->wifi_enabled) {
        return "已关闭";
    }
    if (!net_wifi_connected()) {
        return "连接中";
    }
    return "已连接";
}

const char *net_wifi_ssid(void)
{
    /* 允许用 SIM_WIFI_SSID 注入测试热点名（例如中文名 "优选家7楼"）。 */
    const char *ssid = getenv("SIM_WIFI_SSID");
    if (ssid != NULL && ssid[0] != '\0') return ssid;
    return "HomeWiFi";
}

const char *net_ip(void)
{
    return net_wifi_connected() ? "192.168.1.42" : "0.0.0.0";
}

uint8_t net_wifi_signal(void)
{
    return net_wifi_connected() ? 80 : 0;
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
    s_ble_on_us = esp_timer_get_time();
    settings_save();
}

bool net_ble_connected(void)
{
    const app_settings_t *s = settings_get();
    if (!s->ble_enabled) {
        return false;
    }
    return (esp_timer_get_time() - s_ble_on_us) >= (BLE_CONNECT_MS * 1000);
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
    return "Olfaction-01";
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

bool audio_prompt_play(audio_prompt_id_t prompt)
{
    ESP_LOGI(TAG, "提示音事件 %d（仿真无音频）", (int)prompt);
    return true;
}

void audio_play_test(void)
{
    ESP_LOGI(TAG, "测试播放（仿真无音频），音量 %d，提示音 %s",
             audio_volume(), audio_prompt_enabled() ? "开" : "关");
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

bool cloud_relay_poll_detect_req(cloud_detect_req_t *out)
{
    (void)out;
    return false;
}

void cloud_relay_notify_detect_start(uint32_t duration_ms, const char *origin, bool emit_started)
{
    (void)duration_ms;
    (void)origin;
    (void)emit_started;
}

void cloud_relay_notify_detect_finish(uint32_t duration_ms, const char *origin)
{
    (void)duration_ms;
    (void)origin;
}

void cloud_relay_notify_detect_cancel(const char *origin)
{
    (void)origin;
}
