#include "cmd.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ble_debug.h"
#include "board_pins.h"
#include "buttons.h"
#include "cJSON.h"
#include "cloud_relay.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "i2c_bus.h"
#include "scd41.h"
#include "services.h"
#include "wifi_station.h"

static const char *TAG = "cmd";

#define CMD_UART           UART_NUM_0
#define CMD_UART_RX_BUF    1024
#define CMD_LINE_MAX       320
#define CMD_QUEUE_LEN      8
#define CMD_WORKER_STACK   5120
#define CMD_WORKER_PRIO    3
#define CMD_UART_STACK     3072
#define CMD_UART_PRIO      3

typedef struct {
    char text[CMD_LINE_MAX];
} cmd_msg_t;

static QueueHandle_t s_cmd_queue;
static bool s_inited;
static bool s_serial_started;

static void send_json_obj(cJSON *obj)
{
    if (obj == NULL) {
        return;
    }
    char *raw = cJSON_PrintUnformatted(obj);
    if (raw != NULL) {
        ble_debug_send_line(raw);
        ESP_LOGI(TAG, "OLF_JSON %s", raw);
        cJSON_free(raw);
    }
}

static void reply_ack(bool ok, const char *cmd, const char *detail)
{
    cJSON *obj = cJSON_CreateObject();
    if (obj == NULL) {
        return;
    }
    cJSON_AddStringToObject(obj, "type", "ack");
    cJSON_AddBoolToObject(obj, "ok", ok);
    cJSON_AddStringToObject(obj, "cmd", cmd ? cmd : "");
    if (detail != NULL && detail[0] != '\0') {
        cJSON_AddStringToObject(obj, "detail", detail);
    }
    send_json_obj(obj);
    cJSON_Delete(obj);
}

static const char *json_str(const cJSON *root, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    return (cJSON_IsString(item) && item->valuestring != NULL) ? item->valuestring : NULL;
}

static bool parse_button_key(const char *key, button_id_t *out)
{
    if (key == NULL || out == NULL) {
        return false;
    }
    if (strcmp(key, "left") == 0) {
        *out = BTN_LEFT;
        return true;
    }
    if (strcmp(key, "right") == 0) {
        *out = BTN_RIGHT;
        return true;
    }
    if (strcmp(key, "ok") == 0 || strcmp(key, "confirm") == 0 || strcmp(key, "enter") == 0) {
        *out = BTN_OK;
        return true;
    }
    if (strcmp(key, "back") == 0 || strcmp(key, "cancel") == 0 || strcmp(key, "esc") == 0) {
        *out = BTN_BACK;
        return true;
    }
    return false;
}

static void handle_i2c_scan(void)
{
    uint8_t addrs[16] = {0};
    size_t count = 0;
    const esp_err_t err = i2c_bus_scan(addrs, sizeof(addrs), &count);

    cJSON *obj = cJSON_CreateObject();
    if (obj == NULL) {
        return;
    }
    cJSON_AddStringToObject(obj, "type", "i2c");
    cJSON_AddBoolToObject(obj, "ok", err == ESP_OK);

    cJSON *arr = cJSON_AddArrayToObject(obj, "devices");
    bool has_bme = false;
    bool has_scd = false;
    for (size_t i = 0; i < count; ++i) {
        char hex[8];
        snprintf(hex, sizeof(hex), "0x%02X", addrs[i]);
        cJSON_AddItemToArray(arr, cJSON_CreateString(hex));
        if (addrs[i] == BOARD_BME690_I2C_ADDR) has_bme = true;
        if (addrs[i] == BOARD_SCD4X_I2C_ADDR) has_scd = true;
    }
    cJSON_AddBoolToObject(obj, "bme690", has_bme);
    cJSON_AddBoolToObject(obj, "scd41", has_scd);
    cJSON_AddStringToObject(obj, "error", err == ESP_OK ? "" : esp_err_to_name(err));
    send_json_obj(obj);
    cJSON_Delete(obj);
}

static void handle_aux(void)
{
    scd41_data_t scd = {0};
    scd41_get(&scd);

    cJSON *obj = cJSON_CreateObject();
    if (obj == NULL) {
        return;
    }
    cJSON_AddStringToObject(obj, "type", "aux");
    cJSON_AddBoolToObject(obj, "scd41_present", scd.present);
    cJSON_AddBoolToObject(obj, "scd41_valid", scd.present && scd.valid);
    if (scd.present && scd.valid) {
        cJSON_AddNumberToObject(obj, "co2_ppm", scd.co2_ppm);
        cJSON_AddNumberToObject(obj, "scd41_t_c", isfinite(scd.temperature_c) ? scd.temperature_c : 0.0);
        cJSON_AddNumberToObject(obj, "scd41_rh", isfinite(scd.humidity_pct) ? scd.humidity_pct : 0.0);
    } else {
        cJSON_AddNullToObject(obj, "co2_ppm");
        cJSON_AddNullToObject(obj, "scd41_t_c");
        cJSON_AddNullToObject(obj, "scd41_rh");
    }
    cJSON_AddBoolToObject(obj, "mq137_enabled", false);
    send_json_obj(obj);
    cJSON_Delete(obj);
}

static void send_raw_line(const char *raw)
{
    if (raw == NULL || raw[0] == '\0') {
        return;
    }
    ble_debug_send_line(raw);
    ESP_LOGI(TAG, "OLF_JSON %s", raw);
}

static void handle_wifi_status(void)
{
    char buf[256];
    wifi_station_status_json(buf, sizeof(buf));
    send_raw_line(buf);
}

static void handle_relay_status(void)
{
    char buf[288];
    cloud_relay_status_json(buf, sizeof(buf));
    send_raw_line(buf);
}

static void handle_heater_status(void)
{
    char buf[384];
    if (services_format_heater_json(buf, sizeof(buf)) > 0) {
        send_raw_line(buf);
    }
}

static void on_wifi_status_changed(void)
{
    cloud_relay_on_wifi_changed();
    /* 通过命令队列异步推送，避免在 Wi-Fi 事件回调里直接操作 BLE/日志 */
    (void)cmd_submit_line("{\"cmd\":\"wifi_status\"}");
}

static void handle_line(const char *line)
{
    if (line == NULL || line[0] == '\0') {
        return;
    }

    cJSON *root = cJSON_Parse(line);
    if (root == NULL) {
        ESP_LOGW(TAG, "bad json: %s", line);
        reply_ack(false, "", "bad_json");
        return;
    }

    const char *cmd = json_str(root, "cmd");
    if (cmd == NULL) {
        cmd = json_str(root, "type");
    }

    if (cmd != NULL && strcmp(cmd, "button") == 0) {
        const char *key = json_str(root, "key");
        button_id_t id = BTN_LEFT;
        if (!parse_button_key(key, &id)) {
            reply_ack(false, "button", "invalid_key");
        } else {
            const bool ok = buttons_inject(id);
            ESP_LOGI(TAG, "remote button: %s (%s)", key, ok ? "ok" : "queue_full");
            reply_ack(ok, "button", ok ? key : "queue_full");
        }
    } else if (cmd != NULL && strcmp(cmd, "ping") == 0) {
        reply_ack(true, "ping", "pong");
    } else if (cmd != NULL && strcmp(cmd, "i2c_scan") == 0) {
        handle_i2c_scan();
    } else if (cmd != NULL && strcmp(cmd, "aux") == 0) {
        handle_aux();
    } else if (cmd != NULL && strcmp(cmd, "wifi_status") == 0) {
        handle_wifi_status();
    } else if (cmd != NULL && (strcmp(cmd, "wifi") == 0 || strcmp(cmd, "wifi_set") == 0)) {
        const char *ssid = json_str(root, "ssid");
        const char *pass = json_str(root, "pass");
        if (ssid == NULL || ssid[0] == '\0') {
            reply_ack(false, "wifi", "missing_ssid");
        } else {
            const esp_err_t err = wifi_station_apply(ssid, pass ? pass : "");
            reply_ack(err == ESP_OK, "wifi", err == ESP_OK ? "connecting" : esp_err_to_name(err));
            handle_wifi_status();
        }
    } else if (cmd != NULL && strcmp(cmd, "relay_status") == 0) {
        handle_relay_status();
    } else if (cmd != NULL && strcmp(cmd, "relay_set") == 0) {
        const char *token = json_str(root, "token");
        const char *host = json_str(root, "host");
        const char *path = json_str(root, "path");
        const cJSON *port_item = cJSON_GetObjectItemCaseSensitive(root, "port");
        uint16_t port = 0;
        if (cJSON_IsNumber(port_item) && port_item->valueint > 0 && port_item->valueint <= 65535) {
            port = (uint16_t)port_item->valueint;
        }
        const esp_err_t err = cloud_relay_set_config(token, host, port, path);
        reply_ack(err == ESP_OK, "relay_set", err == ESP_OK ? "saved" : esp_err_to_name(err));
        handle_relay_status();
    } else if (cmd != NULL && strcmp(cmd, "heater_get") == 0) {
        handle_heater_status();
    } else if (cmd != NULL && strcmp(cmd, "heater_set") == 0) {
        const char *profile = json_str(root, "profile");
        const bool ok = sensor_set_heater_profile_by_name(profile);
        reply_ack(ok, "heater_set", ok ? sensor_heater_profile_name(sensor_heater_profile()) : "invalid_profile");
        handle_heater_status();
    } else {
        reply_ack(false, cmd ? cmd : "", "unsupported_cmd");
    }

    cJSON_Delete(root);
}

static void cmd_worker_task(void *arg)
{
    (void)arg;
    cmd_msg_t msg;
    for (;;) {
        if (xQueueReceive(s_cmd_queue, &msg, portMAX_DELAY) == pdTRUE) {
            handle_line(msg.text);
        }
    }
}

static void serial_rx_task(void *arg)
{
    (void)arg;
    char line[CMD_LINE_MAX];
    size_t len = 0;

    for (;;) {
        uint8_t ch = 0;
        const int n = uart_read_bytes(CMD_UART, &ch, 1, pdMS_TO_TICKS(200));
        if (n <= 0) {
            continue;
        }
        if (ch == '\n' || ch == '\r') {
            if (len > 0) {
                line[len] = '\0';
                (void)cmd_submit_line(line);
                len = 0;
            }
            continue;
        }
        if (len < sizeof(line) - 1) {
            line[len++] = (char)ch;
        }
    }
}

bool cmd_submit_line(const char *line)
{
    if (!s_inited || s_cmd_queue == NULL || line == NULL || line[0] == '\0') {
        return false;
    }
    cmd_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    size_t n = strnlen(line, sizeof(msg.text) - 1);
    while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ')) {
        --n;
    }
    if (n == 0) {
        return false;
    }
    memcpy(msg.text, line, n);
    msg.text[n] = '\0';
    if (xQueueSend(s_cmd_queue, &msg, 0) != pdTRUE) {
        ESP_LOGW(TAG, "cmd queue full, drop: %s", msg.text);
        return false;
    }
    return true;
}

void cmd_init(void)
{
    if (s_inited) {
        return;
    }
    s_cmd_queue = xQueueCreate(CMD_QUEUE_LEN, sizeof(cmd_msg_t));
    if (s_cmd_queue == NULL) {
        ESP_LOGE(TAG, "cmd queue create failed");
        return;
    }
    if (xTaskCreate(cmd_worker_task, "cmd_worker", CMD_WORKER_STACK,
                    NULL, CMD_WORKER_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "cmd worker task create failed");
        vQueueDelete(s_cmd_queue);
        s_cmd_queue = NULL;
        return;
    }
    s_inited = true;
    wifi_station_set_status_cb(on_wifi_status_changed);
    ESP_LOGI(TAG, "async command channel ready (button / ping / i2c_scan / aux / wifi / relay)");
}

void cmd_start_serial_rx(void)
{
    if (s_serial_started) {
        return;
    }
    if (!uart_is_driver_installed(CMD_UART)) {
        esp_err_t err = uart_driver_install(CMD_UART, CMD_UART_RX_BUF, 0, 0, NULL, 0);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGW(TAG, "uart0 driver install failed: %s", esp_err_to_name(err));
            return;
        }
    }
    if (xTaskCreate(serial_rx_task, "cmd_uart", CMD_UART_STACK,
                    NULL, CMD_UART_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "cmd uart task create failed");
        return;
    }
    s_serial_started = true;
    ESP_LOGI(TAG, "serial command RX ready on UART0");
}
