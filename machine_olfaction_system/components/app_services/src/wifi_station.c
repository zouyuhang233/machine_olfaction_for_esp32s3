#include "wifi_station.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "wifi_sta";

#define WIFI_CFG_NS    "wifi_cfg"
#define WIFI_KEY_SSID  "ssid"
#define WIFI_KEY_PASS  "pass"
#define WIFI_MAX_RETRY 8

static bool s_netif_ready;
static bool s_wifi_inited;
static bool s_inited;
static bool s_started;
static bool s_connected;
static bool s_enabled = true;
static int s_retry;
static char s_ssid[33];
static char s_pass[65];
static char s_ip[16] = "0.0.0.0";

static void (*s_status_cb)(void);

static void notify_status(void)
{
    if (s_status_cb) {
        s_status_cb();
    }
}

static void load_credentials(void)
{
    nvs_handle_t h;
    if (nvs_open(WIFI_CFG_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }

    size_t len = sizeof(s_ssid);
    if (nvs_get_str(h, WIFI_KEY_SSID, s_ssid, &len) != ESP_OK) {
        s_ssid[0] = '\0';
    }
    len = sizeof(s_pass);
    if (nvs_get_str(h, WIFI_KEY_PASS, s_pass, &len) != ESP_OK) {
        s_pass[0] = '\0';
    }
    nvs_close(h);
}

static void save_credentials(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open(WIFI_CFG_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open failed, credentials not persisted");
        return;
    }
    (void)nvs_set_str(h, WIFI_KEY_SSID, ssid);
    (void)nvs_set_str(h, WIFI_KEY_PASS, pass);
    (void)nvs_commit(h);
    nvs_close(h);
}

static esp_err_t apply_config_and_connect(void)
{
    if (!s_started || !s_enabled || s_ssid[0] == '\0') {
        return ESP_ERR_INVALID_STATE;
    }

    wifi_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    const size_t ssid_len = strlen(s_ssid) < sizeof(cfg.sta.ssid) ? strlen(s_ssid) : sizeof(cfg.sta.ssid) - 1;
    memcpy(cfg.sta.ssid, s_ssid, ssid_len);
    const size_t pass_len = strlen(s_pass) < sizeof(cfg.sta.password) ? strlen(s_pass) : sizeof(cfg.sta.password) - 1;
    memcpy(cfg.sta.password, s_pass, pass_len);
    cfg.sta.threshold.authmode = s_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.pmf_cfg.required = false;

    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set_config failed: %s", esp_err_to_name(err));
        return err;
    }

    s_retry = 0;
    s_connected = false;
    strcpy(s_ip, "0.0.0.0");
    (void)esp_wifi_disconnect();

    err = esp_wifi_connect();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "connecting to \"%s\" (auth=%s)", s_ssid, s_pass[0] ? "wpa2" : "open");
    } else if (err == ESP_ERR_WIFI_CONN) {
        ESP_LOGW(TAG, "connect already in progress");
    } else {
        ESP_LOGW(TAG, "connect failed: %s", esp_err_to_name(err));
    }
    notify_status();
    return err == ESP_ERR_WIFI_CONN ? ESP_OK : err;
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;

    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            s_started = true;
            if (s_enabled && s_ssid[0] != '\0') {
                (void)apply_config_and_connect();
            }
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            const wifi_event_sta_disconnected_t *disc =
                (const wifi_event_sta_disconnected_t *)data;
            const uint8_t reason = disc ? disc->reason : 0;
            const bool was = s_connected;
            s_connected = false;
            strcpy(s_ip, "0.0.0.0");
            if (s_enabled && s_ssid[0] != '\0' && s_retry < WIFI_MAX_RETRY) {
                ++s_retry;
                ESP_LOGW(TAG, "disconnected (reason=%u%s), retry %d/%d",
                         (unsigned)reason,
                         reason == WIFI_REASON_NO_AP_FOUND ? " NO_AP_FOUND/5GHz?" : "",
                         s_retry, WIFI_MAX_RETRY);
                (void)esp_wifi_connect();
            } else if (s_enabled && s_ssid[0] != '\0') {
                ESP_LOGW(TAG, "give up after %d retries (last reason=%u)",
                         WIFI_MAX_RETRY, (unsigned)reason);
            }
            if (was || s_retry >= WIFI_MAX_RETRY) {
                notify_status();
            }
            break;
        }
        default:
            break;
        }
        return;
    }

    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_connected = true;
        s_retry = 0;
        ESP_LOGI(TAG, "got ip %s (free_int=%u)", s_ip, (unsigned)esp_get_free_internal_heap_size());
        notify_status();
    }
}

esp_err_t wifi_station_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }

    if (!s_netif_ready) {
        load_credentials();

        esp_err_t err = esp_netif_init();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "netif init failed: %s", esp_err_to_name(err));
            return err;
        }
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "event loop create failed: %s", esp_err_to_name(err));
            return err;
        }
        if (esp_netif_create_default_wifi_sta() == NULL) {
            ESP_LOGE(TAG, "create default wifi sta failed");
            return ESP_FAIL;
        }
        s_netif_ready = true;
    }

    if (!s_wifi_inited) {
        wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
        init_cfg.static_rx_buf_num = 4;
        init_cfg.dynamic_rx_buf_num = 12;
        init_cfg.static_tx_buf_num = 6;
        init_cfg.tx_buf_type = 0;
        init_cfg.cache_tx_buf_num = 4;
        init_cfg.mgmt_sbuf_num = 6;
        init_cfg.ampdu_rx_enable = 0;
        init_cfg.ampdu_tx_enable = 0;

        esp_err_t err = esp_wifi_init(&init_cfg);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_wifi_init failed: %s (free_int=%u)",
                     esp_err_to_name(err), (unsigned)esp_get_free_internal_heap_size());
            return err;
        }

        err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                  wifi_event_handler, NULL, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register wifi event failed: %s", esp_err_to_name(err));
            return err;
        }
        err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                  wifi_event_handler, NULL, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register ip event failed: %s", esp_err_to_name(err));
            return err;
        }

        err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "set mode failed: %s", esp_err_to_name(err));
            return err;
        }
        s_wifi_inited = true;
    }

    if (!s_started) {
        const esp_err_t err = esp_wifi_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "wifi start failed: %s", esp_err_to_name(err));
            return err;
        }
    }

    s_inited = true;
    ESP_LOGI(TAG, "wifi station ready (stored ssid: \"%s\", free_int=%u)",
             s_ssid[0] ? s_ssid : "", (unsigned)esp_get_free_internal_heap_size());
    return ESP_OK;
}

esp_err_t wifi_station_apply(const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    s_enabled = true;
    const esp_err_t init_err = wifi_station_init();
    if (init_err != ESP_OK) {
        return init_err;
    }

    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%s", pass ? pass : "");
    save_credentials(s_ssid, s_pass);
    return apply_config_and_connect();
}

esp_err_t wifi_station_set_enabled(bool enabled)
{
    s_enabled = enabled;
    if (!enabled) {
        if (s_inited) {
            (void)esp_wifi_disconnect();
        }
        s_connected = false;
        s_retry = 0;
        strcpy(s_ip, "0.0.0.0");
        notify_status();
        return ESP_OK;
    }

    const esp_err_t err = wifi_station_init();
    if (err != ESP_OK) {
        return err;
    }
    if (s_ssid[0] == '\0') {
        return ESP_ERR_INVALID_STATE;
    }
    return apply_config_and_connect();
}

bool wifi_station_is_connected(void)
{
    return s_connected;
}

bool wifi_station_is_ready(void)
{
    return s_inited;
}

const char *wifi_station_ssid(void)
{
    return s_ssid;
}

const char *wifi_station_ip(void)
{
    return s_connected ? s_ip : "0.0.0.0";
}

int wifi_station_rssi(void)
{
    if (!s_connected) {
        return 0;
    }
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        return ap.rssi;
    }
    return 0;
}

void wifi_station_status_json(char *out, size_t len)
{
    if (out == NULL || len == 0) {
        return;
    }

    const char *state = "idle";
    if (!s_enabled) {
        state = "idle";
    } else if (s_connected) {
        state = "connected";
    } else if (s_ssid[0] != '\0') {
        state = (s_retry >= WIFI_MAX_RETRY) ? "failed" : "connecting";
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        snprintf(out, len, "{\"type\":\"wifi\",\"state\":\"%s\"}", state);
        return;
    }
    cJSON_AddStringToObject(root, "type", "wifi");
    cJSON_AddStringToObject(root, "state", state);
    cJSON_AddStringToObject(root, "ssid", s_ssid);
    cJSON_AddStringToObject(root, "ip", wifi_station_ip());
    cJSON_AddNumberToObject(root, "rssi", wifi_station_rssi());
    cJSON_AddBoolToObject(root, "ready", s_inited);

    char *text = cJSON_PrintUnformatted(root);
    if (text != NULL) {
        snprintf(out, len, "%s", text);
        cJSON_free(text);
    }
    cJSON_Delete(root);
}

void wifi_station_set_status_cb(void (*cb)(void))
{
    s_status_cb = cb;
}
