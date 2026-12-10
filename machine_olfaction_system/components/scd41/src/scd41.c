#include "scd41.h"

#include <string.h>

#include "board_pins.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "i2c_bus.h"

static const char *TAG = "scd41";
static const TickType_t I2C_TIMEOUT = pdMS_TO_TICKS(100);
static const uint32_t MEASURE_INTERVAL_MS = 5000;
static const uint32_t PROBE_RETRY_MS = 10000;

/* SCD4x 命令 */
#define SCD4X_CMD_START_PERIODIC   0x21B1
#define SCD4X_CMD_READ_MEASUREMENT 0xEC05
#define SCD4X_CMD_STOP_PERIODIC    0x3F86
#define SCD4X_CMD_GET_DATA_READY   0xE4B8
#define SCD4X_CMD_GET_SERIAL       0x3682
#define SCD4X_CMD_WAKE_UP          0x36F6

static SemaphoreHandle_t s_lock;
static scd41_data_t s_data;
static int64_t s_last_probe_us;
static int64_t s_started_us;
static uint8_t s_fail_count;

static uint8_t crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static bool words_crc_ok(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0 || (len % 3) != 0) {
        return false;
    }
    for (size_t i = 0; i < len; i += 3) {
        if (crc8(data + i, 2) != data[i + 2]) {
            return false;
        }
    }
    return true;
}

static esp_err_t send_cmd(uint16_t cmd)
{
    const uint8_t frame[2] = {(uint8_t)(cmd >> 8), (uint8_t)(cmd & 0xFF)};
    return i2c_bus_write(BOARD_SCD4X_I2C_ADDR, frame, sizeof(frame), I2C_TIMEOUT);
}

static void ensure_lock(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
}

static void set_error(esp_err_t err)
{
    if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_data.last_error = err;
        xSemaphoreGive(s_lock);
    }
}

esp_err_t scd41_probe(void)
{
    ensure_lock();
    if (s_data.present) {
        return ESP_OK;
    }

    int64_t now = esp_timer_get_time();
    if (s_last_probe_us != 0 && (now - s_last_probe_us) < (int64_t)PROBE_RETRY_MS * 1000) {
        return ESP_ERR_NOT_FOUND;
    }
    s_last_probe_us = now;

    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        set_error(err);
        return err;
    }

    /* 唤醒 -> 停止周期测量 -> 读串口号，验证 CRC 和器件存在。 */
    (void)send_cmd(SCD4X_CMD_WAKE_UP);
    vTaskDelay(pdMS_TO_TICKS(20));
    (void)send_cmd(SCD4X_CMD_STOP_PERIODIC);
    vTaskDelay(pdMS_TO_TICKS(500));

    err = send_cmd(SCD4X_CMD_GET_SERIAL);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(1));
        uint8_t serial[9] = {0};
        err = i2c_bus_read(BOARD_SCD4X_I2C_ADDR, serial, sizeof(serial), I2C_TIMEOUT);
        if (err == ESP_OK && !words_crc_ok(serial, sizeof(serial))) {
            err = ESP_ERR_INVALID_CRC;
        }
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "SCD40/41 已连接: serial=%02X%02X%02X%02X%02X%02X",
                     serial[0], serial[1], serial[3], serial[4], serial[6], serial[7]);
        }
    }

    if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_data.present = (err == ESP_OK);
        s_data.running = false;
        s_data.valid = false;
        s_data.last_error = err;
        xSemaphoreGive(s_lock);
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "0x%02X 未接入或读取失败: %s", BOARD_SCD4X_I2C_ADDR, esp_err_to_name(err));
    }
    return err;
}

esp_err_t scd41_start(void)
{
    if (!s_data.present) {
        esp_err_t probe_err = scd41_probe();
        if (probe_err != ESP_OK) {
            return probe_err;
        }
    }
    if (s_data.running) {
        return ESP_OK;
    }

    (void)send_cmd(SCD4X_CMD_WAKE_UP);
    vTaskDelay(pdMS_TO_TICKS(20));
    (void)send_cmd(SCD4X_CMD_STOP_PERIODIC);
    vTaskDelay(pdMS_TO_TICKS(500));

    esp_err_t err = send_cmd(SCD4X_CMD_START_PERIODIC);
    if (err == ESP_OK) {
        s_started_us = esp_timer_get_time();
        if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_data.running = true;
            s_data.valid = false;
            s_data.last_error = ESP_OK;
            xSemaphoreGive(s_lock);
        }
        ESP_LOGI(TAG, "周期测量已启动，约 5 s 后首次读数");
    } else {
        set_error(err);
        ESP_LOGW(TAG, "启动周期测量失败: %s", esp_err_to_name(err));
    }
    return err;
}

static esp_err_t read_data_ready(bool *ready)
{
    esp_err_t err = send_cmd(SCD4X_CMD_GET_DATA_READY);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(1));

    uint8_t buf[3] = {0};
    err = i2c_bus_read(BOARD_SCD4X_I2C_ADDR, buf, sizeof(buf), I2C_TIMEOUT);
    if (err != ESP_OK) {
        return err;
    }
    if (!words_crc_ok(buf, sizeof(buf))) {
        return ESP_ERR_INVALID_CRC;
    }

    uint16_t status = ((uint16_t)buf[0] << 8) | buf[1];
    *ready = (status & 0x07FF) != 0;
    return ESP_OK;
}

esp_err_t scd41_poll(void)
{
    if (!s_data.present) {
        esp_err_t err = scd41_probe();
        if (err != ESP_OK) {
            return err;
        }
    }
    if (!s_data.running) {
        esp_err_t err = scd41_start();
        if (err != ESP_OK) {
            return err;
        }
    }

    int64_t now = esp_timer_get_time();
    if ((now - s_started_us) < (int64_t)MEASURE_INTERVAL_MS * 1000) {
        return ESP_ERR_NOT_FINISHED;
    }

    bool ready = false;
    esp_err_t err = read_data_ready(&ready);
    if (err == ESP_OK && !ready) {
        return ESP_ERR_NOT_FINISHED;
    }
    if (err != ESP_OK) {
        set_error(err);
        s_fail_count++;
        if (s_fail_count >= 3) {
            if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_data.present = false;
                s_data.running = false;
                s_data.valid = false;
                xSemaphoreGive(s_lock);
            }
            s_fail_count = 0;
            ESP_LOGW(TAG, "连续读取失败，暂停并等待下一次探测");
        }
        return err;
    }

    err = send_cmd(SCD4X_CMD_READ_MEASUREMENT);
    if (err != ESP_OK) {
        set_error(err);
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(1));

    uint8_t buf[9] = {0};
    err = i2c_bus_read(BOARD_SCD4X_I2C_ADDR, buf, sizeof(buf), I2C_TIMEOUT);
    if (err == ESP_OK && !words_crc_ok(buf, sizeof(buf))) {
        err = ESP_ERR_INVALID_CRC;
    }
    if (err != ESP_OK) {
        set_error(err);
        s_fail_count++;
        return err;
    }

    uint16_t co2 = ((uint16_t)buf[0] << 8) | buf[1];
    uint16_t temp_raw = ((uint16_t)buf[3] << 8) | buf[4];
    uint16_t hum_raw = ((uint16_t)buf[6] << 8) | buf[7];

    if (s_lock != NULL && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_data.valid = true;
        s_data.co2_ppm = co2;
        s_data.temperature_c = -45.0f + 175.0f * (float)temp_raw / 65535.0f;
        s_data.humidity_pct = 100.0f * (float)hum_raw / 65535.0f;
        s_data.sample_count++;
        s_data.timestamp_us = now;
        s_data.last_error = ESP_OK;
        xSemaphoreGive(s_lock);
    }
    s_fail_count = 0;
    s_started_us = now; /* 下一次读数至少再等 5 s */
    return ESP_OK;
}

void scd41_get(scd41_data_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->last_error = ESP_ERR_INVALID_STATE;
    if (s_lock == NULL || xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    *out = s_data;
    xSemaphoreGive(s_lock);
}

bool scd41_present(void)
{
    return s_data.present;
}

const char *scd41_status_text(void)
{
    scd41_data_t d;
    scd41_get(&d);
    if (!d.present) {
        return "SCD41 未接入";
    }
    if (!d.valid) {
        return "SCD41 预热中";
    }
    return "SCD41 正常";
}
