#include "mq137.h"

#include <math.h>
#include <string.h>

#include "board_pins.h"
#include "bsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "i2c_bus.h"

static const char *TAG = "mq137";
static const TickType_t I2C_TIMEOUT = pdMS_TO_TICKS(100);
static const uint32_t PROBE_RETRY_MS = 10000;
static const float ADC_FULL_SCALE_V = 2.048f;
static const float SENSOR_MIN_V = 0.01f;

#define ADS1115_REG_CONVERSION 0x00
#define ADS1115_REG_CONFIG     0x01

#define ADS1115_PGA_2_048V    0x0200
#define ADS1115_MODE_SINGLE   0x0100
#define ADS1115_DR_128SPS     0x0080
#define ADS1115_COMP_DISABLE  0x0003

static SemaphoreHandle_t s_lock;
static mq137_data_t s_data;
static int64_t s_last_probe_us;
static int64_t s_heat_start_us;
static uint8_t s_fail_count;

static uint16_t ads1115_config(uint8_t channel)
{
    if (channel > 3) {
        channel = 0;
    }
    const uint16_t mux = (uint16_t)(0x4000 + ((uint16_t)channel << 12));
    return 0x8000 | mux | ADS1115_PGA_2_048V | ADS1115_MODE_SINGLE |
           ADS1115_DR_128SPS | ADS1115_COMP_DISABLE;
}

static esp_err_t ads1115_write_config(uint8_t channel)
{
    uint16_t cfg = ads1115_config(channel);
    uint8_t buf[2] = {(uint8_t)(cfg >> 8), (uint8_t)(cfg & 0xFF)};
    return i2c_bus_write_reg(BOARD_ADS1115_I2C_ADDR, ADS1115_REG_CONFIG,
                             buf, sizeof(buf), I2C_TIMEOUT);
}

static esp_err_t ads1115_read_conversion(int16_t *raw)
{
    if (raw == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t buf[2] = {0};
    esp_err_t err = i2c_bus_read_reg(BOARD_ADS1115_I2C_ADDR, ADS1115_REG_CONVERSION,
                                     buf, sizeof(buf), I2C_TIMEOUT);
    if (err == ESP_OK) {
        *raw = (int16_t)(((uint16_t)buf[0] << 8) | buf[1]);
    }
    return err;
}

static esp_err_t ads1115_probe(void)
{
    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        return err;
    }

    uint16_t expected = ads1115_config(0);
    err = ads1115_write_config(0);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(10));

    uint8_t buf[2] = {0};
    err = i2c_bus_read_reg(BOARD_ADS1115_I2C_ADDR, ADS1115_REG_CONFIG,
                           buf, sizeof(buf), I2C_TIMEOUT);
    if (err != ESP_OK) {
        return err;
    }
    uint16_t actual = ((uint16_t)buf[0] << 8) | buf[1];
    if ((actual & 0x7FFF) != (expected & 0x7FFF)) {
        ESP_LOGW(TAG, "ADS1115 配置回读不一致: 0x%04X != 0x%04X", actual, expected);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

static void ensure_lock(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
}

static esp_err_t set_heater_internal(bool on)
{
    bsp_mq137_heater_set(on);
    s_data.heater_on = on;
    s_data.valid = false;
    if (on) {
        s_heat_start_us = esp_timer_get_time();
        s_data.warmup_remaining_ms = MQ137_WARMUP_MS;
    } else {
        s_heat_start_us = 0;
        s_data.warmup_remaining_ms = 0;
    }
    return ESP_OK;
}

esp_err_t mq137_probe(void)
{
    ensure_lock();
    if (s_data.ads1115_present) {
        return ESP_OK;
    }

    int64_t now = esp_timer_get_time();
    if (s_last_probe_us != 0 && (now - s_last_probe_us) < (int64_t)PROBE_RETRY_MS * 1000) {
        return ESP_ERR_NOT_FOUND;
    }
    s_last_probe_us = now;

    esp_err_t err = ads1115_probe();
    if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_data.ads1115_present = (err == ESP_OK);
        s_data.last_error = err;
        xSemaphoreGive(s_lock);
    }

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "ADS1115 已连接: 0x%02X, MQ-137 -> AIN%d",
                 BOARD_ADS1115_I2C_ADDR, BOARD_MQ137_ADS_CHANNEL);
#if MQ137_AUTO_HEAT_ON_PROBE
        (void)mq137_set_heater(true);
        ESP_LOGW(TAG, "MQ-137 自动加热已开启: 请确认外部 MOSFET 和 5V 加热丝已接好");
#endif
    } else {
        ESP_LOGW(TAG, "ADS1115 未接入或读取失败: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t mq137_set_heater(bool on)
{
    ensure_lock();
    if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = set_heater_internal(on);
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
    ESP_LOGI(TAG, "MQ-137 加热 %s", on ? "ON" : "OFF");
    return err;
}

esp_err_t mq137_poll(void)
{
    if (!s_data.ads1115_present) {
        esp_err_t err = mq137_probe();
        if (err != ESP_OK) {
            return err;
        }
    }

    if (!s_data.heater_on) {
#if MQ137_AUTO_HEAT_ON_PROBE
        (void)mq137_set_heater(true);
#endif
        return ESP_ERR_NOT_FINISHED;
    }

    int64_t now = esp_timer_get_time();
    int64_t warmup_us = (int64_t)MQ137_WARMUP_MS * 1000;
    if (s_heat_start_us == 0 || (now - s_heat_start_us) < warmup_us) {
        int64_t remain_us = warmup_us - (now - s_heat_start_us);
        uint32_t remain_ms = remain_us > 0 ? (uint32_t)(remain_us / 1000) : 0;
        if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_data.warmup_remaining_ms = remain_ms;
            s_data.valid = false;
            xSemaphoreGive(s_lock);
        }
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ads1115_write_config(BOARD_MQ137_ADS_CHANNEL);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(12));
        int16_t raw = 0;
        err = ads1115_read_conversion(&raw);
        if (err == ESP_OK) {
            uint16_t raw_u = raw > 0 ? (uint16_t)raw : 0;
            float adc_v = (float)raw_u * ADC_FULL_SCALE_V / 32767.0f;
            float sensor_v = adc_v * BOARD_MQ137_ADC_DIVIDER_RATIO;
            float rs = NAN;
            bool valid = sensor_v > SENSOR_MIN_V &&
                         sensor_v < (BOARD_MQ137_CIRCUIT_VOLTAGE_V - SENSOR_MIN_V);
            if (valid) {
                rs = (BOARD_MQ137_CIRCUIT_VOLTAGE_V - sensor_v) *
                     BOARD_MQ137_LOAD_RESISTOR_KOHM / sensor_v;
            }

            if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_data.adc_raw = raw_u;
                s_data.adc_voltage_v = adc_v;
                s_data.sensor_voltage_v = sensor_v;
                s_data.rs_kohm = rs;
                s_data.valid = valid;
                s_data.warmup_remaining_ms = 0;
                s_data.sample_count++;
                s_data.timestamp_us = now;
                s_data.last_error = ESP_OK;
                xSemaphoreGive(s_lock);
            }
            s_fail_count = 0;
        }
    }

    if (err != ESP_OK) {
        if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_data.valid = false;
            s_data.last_error = err;
            xSemaphoreGive(s_lock);
        }
        s_fail_count++;
        if (s_fail_count >= 3) {
            if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_data.ads1115_present = false;
                s_data.valid = false;
                xSemaphoreGive(s_lock);
            }
            s_fail_count = 0;
            ESP_LOGW(TAG, "ADS1115 连续读取失败，暂停并等待下一次探测");
        }
    }
    return err;
}

void mq137_get(mq137_data_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->rs_kohm = NAN;
    out->last_error = ESP_ERR_INVALID_STATE;
    if (s_lock == NULL || xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    *out = s_data;
    xSemaphoreGive(s_lock);
}

bool mq137_ads1115_present(void)
{
    return s_data.ads1115_present;
}

const char *mq137_status_text(void)
{
    mq137_data_t d;
    mq137_get(&d);
    if (!d.ads1115_present) {
        return "ADS1115 未接入";
    }
    if (!d.heater_on) {
        return "MQ-137 未加热";
    }
    if (!d.valid) {
        return "MQ-137 预热中";
    }
    return "MQ-137 正常";
}
