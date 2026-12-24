#include "cloud_relay.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>

#include "ble_debug.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "nvs.h"
#include "services.h"
#include "wifi_station.h"

static const char *TAG = "cloud_relay";

#define RELAY_CFG_NS         "relay_cfg"
#define RELAY_KEY_HOST       "host"
#define RELAY_KEY_PORT       "port"
#define RELAY_KEY_PATH       "path"
#define RELAY_KEY_TOKEN      "token"

#define RELAY_DEFAULT_HOST   "zouyuhang.online"
#define RELAY_DEFAULT_PORT   443
#define RELAY_DEFAULT_PATH   "/host-h5/device"

#define RELAY_TASK_STACK     8192
#define RELAY_TASK_PRIO      4
#define RELAY_RX_BUF_SIZE    1024
#define RELAY_TX_BUF_SIZE    1024
#define RELAY_TX_QUEUE_LEN   8
#define RELAY_TX_ITEM_SIZE   384
#define RELAY_SENSOR_MS      1000
#define RELAY_PING_MS        25000
#define RELAY_POLL_MS        40
#define RELAY_PROGRESS_US    220000LL

typedef struct {
    bool active;
    int64_t start_us;
    int64_t duration_us;
    int64_t last_progress_us;
    uint32_t last_sample_seq;
    char origin[16];
    double temp_sum;
    double humi_sum;
    double press_sum;
    double rs_sum;
    double co2_sum;
    int temp_n;
    int humi_n;
    int press_n;
    int rs_n;
    int co2_n;
    int sample_count;
    bool all_heat_stable;
} remote_detect_t;

static SemaphoreHandle_t s_lock;
static bool s_inited;
static volatile bool s_connected;
static volatile bool s_reconnect_req;
static volatile int s_viewers;
static char s_host[64] = RELAY_DEFAULT_HOST;
static uint16_t s_port = RELAY_DEFAULT_PORT;
static char s_path[64] = RELAY_DEFAULT_PATH;
static char s_token[96] = "";
static char s_last_error[64] = "";

static char s_tx_q[RELAY_TX_QUEUE_LEN][RELAY_TX_ITEM_SIZE];
static int s_tx_head;
static int s_tx_tail;
static int s_tx_count;

static cloud_detect_req_t s_pending_req;
static remote_detect_t s_detect;

static void sanitize_origin(const char *src, char *dst, size_t dst_sz)
{
    if (dst == NULL || dst_sz == 0) return;
    if (src == NULL || src[0] == '\0') {
        snprintf(dst, dst_sz, "device");
        return;
    }
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_sz; ++i) {
        char c = src[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-') {
            dst[j++] = c;
        }
    }
    if (j == 0) {
        snprintf(dst, dst_sz, "remote");
    } else {
        dst[j] = '\0';
    }
}

/* 调用前须已持有 s_lock */
static void enqueue_tx_locked(const char *json)
{
    if (!s_connected || json == NULL || json[0] == '\0') return;
    if (s_tx_count >= RELAY_TX_QUEUE_LEN) {
        /* 丢弃最旧一条，保证最新状态不丢失 */
        s_tx_head = (s_tx_head + 1) % RELAY_TX_QUEUE_LEN;
        s_tx_count--;
    }
    snprintf(s_tx_q[s_tx_tail], RELAY_TX_ITEM_SIZE, "%s", json);
    s_tx_tail = (s_tx_tail + 1) % RELAY_TX_QUEUE_LEN;
    s_tx_count++;
}

static bool dequeue_tx(char *out, size_t out_sz)
{
    if (s_lock == NULL || out == NULL || out_sz == 0) return false;
    bool got = false;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (s_tx_count > 0) {
            snprintf(out, out_sz, "%s", s_tx_q[s_tx_head]);
            s_tx_head = (s_tx_head + 1) % RELAY_TX_QUEUE_LEN;
            s_tx_count--;
            got = true;
        }
        xSemaphoreGive(s_lock);
    }
    return got;
}

static void set_last_error(const char *msg)
{
    if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        snprintf(s_last_error, sizeof(s_last_error), "%s", msg ? msg : "");
        xSemaphoreGive(s_lock);
    }
}

static void load_config(void)
{
    nvs_handle_t h;
    if (nvs_open(RELAY_CFG_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(s_host);
    if (nvs_get_str(h, RELAY_KEY_HOST, s_host, &len) != ESP_OK || s_host[0] == '\0') {
        snprintf(s_host, sizeof(s_host), "%s", RELAY_DEFAULT_HOST);
    }
    uint16_t port = RELAY_DEFAULT_PORT;
    if (nvs_get_u16(h, RELAY_KEY_PORT, &port) == ESP_OK && port > 0) {
        s_port = port;
    }
    len = sizeof(s_path);
    if (nvs_get_str(h, RELAY_KEY_PATH, s_path, &len) != ESP_OK || s_path[0] == '\0') {
        snprintf(s_path, sizeof(s_path), "%s", RELAY_DEFAULT_PATH);
    }
    len = sizeof(s_token);
    if (nvs_get_str(h, RELAY_KEY_TOKEN, s_token, &len) != ESP_OK) {
        s_token[0] = '\0';
    }
    nvs_close(h);
}

static void save_config(void)
{
    nvs_handle_t h;
    if (nvs_open(RELAY_CFG_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open relay_cfg failed");
        return;
    }
    (void)nvs_set_str(h, RELAY_KEY_HOST, s_host);
    (void)nvs_set_u16(h, RELAY_KEY_PORT, s_port);
    (void)nvs_set_str(h, RELAY_KEY_PATH, s_path);
    (void)nvs_set_str(h, RELAY_KEY_TOKEN, s_token);
    (void)nvs_commit(h);
    nvs_close(h);
}

static bool tls_write_all(esp_tls_t *tls, const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    int retries = 0;
    while (sent < len) {
        const ssize_t n = esp_tls_conn_write(tls, buf + sent, len - sent);
        if (n > 0) {
            sent += (size_t)n;
            retries = 0;
        } else if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) {
            if (++retries > 50) {
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        } else {
            return false;
        }
    }
    return true;
}

static bool tls_read_exact(esp_tls_t *tls, uint8_t *buf, size_t len, int timeout_ms)
{
    size_t got = 0;
    const int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000LL;
    while (got < len) {
        const ssize_t n = esp_tls_conn_read(tls, buf + got, len - got);
        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) {
            if (esp_timer_get_time() >= deadline) {
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        return false;
    }
    return true;
}

/* 发送 RFC 6455 客户端掩码帧（opcode: 0x1 文本 / 0x8 Close / 0x9 Ping / 0xA Pong） */
static bool ws_send_frame(esp_tls_t *tls, uint8_t opcode, const uint8_t *payload, size_t len)
{
    uint8_t header[14];
    size_t hlen = 0;
    header[hlen++] = (uint8_t)(0x80U | (opcode & 0x0FU));
    if (len < 126U) {
        header[hlen++] = (uint8_t)(0x80U | len);
    } else if (len <= 0xFFFFU) {
        header[hlen++] = 0x80U | 126U;
        header[hlen++] = (uint8_t)((len >> 8) & 0xFFU);
        header[hlen++] = (uint8_t)(len & 0xFFU);
    } else {
        return false;
    }

    uint8_t mask[4];
    esp_fill_random(mask, sizeof(mask));
    memcpy(header + hlen, mask, sizeof(mask));
    hlen += sizeof(mask);

    if (!tls_write_all(tls, header, hlen)) {
        return false;
    }
    if (len == 0) {
        return true;
    }

    static uint8_t masked[RELAY_TX_BUF_SIZE];
    if (len > sizeof(masked)) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        masked[i] = payload[i] ^ mask[i & 3U];
    }
    return tls_write_all(tls, masked, len);
}

static bool ws_send_text(esp_tls_t *tls, const char *text)
{
    if (tls == NULL || text == NULL) {
        return false;
    }
    return ws_send_frame(tls, 0x1U, (const uint8_t *)text, strlen(text));
}

static bool ws_handshake(esp_tls_t *tls, const char *host, uint16_t port,
                         const char *path, const char *token)
{
    uint8_t nonce[16];
    esp_fill_random(nonce, sizeof(nonce));
    unsigned char key_b64[32] = {0};
    size_t b64_len = 0;
    if (mbedtls_base64_encode(key_b64, sizeof(key_b64) - 1, &b64_len, nonce, sizeof(nonce)) != 0) {
        return false;
    }

    char req[512];
    int n = snprintf(req, sizeof(req),
                     "GET %s HTTP/1.1\r\n"
                     "Host: %s:%u\r\n"
                     "Upgrade: websocket\r\n"
                     "Connection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\n"
                     "Sec-WebSocket-Version: 13\r\n"
                     "X-Relay-Token: %s\r\n"
                     "\r\n",
                     path, host, (unsigned)port, (const char *)key_b64, token);
    if (n <= 0 || (size_t)n >= sizeof(req)) {
        return false;
    }
    if (!tls_write_all(tls, (const uint8_t *)req, (size_t)n)) {
        set_last_error("handshake_write_failed");
        return false;
    }

    char resp[512];
    size_t rlen = 0;
    const int64_t deadline = esp_timer_get_time() + 10000000LL;
    while (rlen < sizeof(resp) - 1) {
        uint8_t ch = 0;
        const ssize_t r = esp_tls_conn_read(tls, &ch, 1);
        if (r == 1) {
            resp[rlen++] = (char)ch;
            resp[rlen] = '\0';
            if (rlen >= 4 && memcmp(resp + rlen - 4, "\r\n\r\n", 4) == 0) {
                break;
            }
        } else if (r == ESP_TLS_ERR_SSL_WANT_READ || r == ESP_TLS_ERR_SSL_WANT_WRITE) {
            if (esp_timer_get_time() >= deadline) {
                set_last_error("handshake_timeout");
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        } else {
            set_last_error("handshake_read_failed");
            return false;
        }
    }

    if (strstr(resp, " 101 ") == NULL) {
        ESP_LOGW(TAG, "ws upgrade rejected: %.64s", resp);
        set_last_error("upgrade_rejected");
        return false;
    }
    return true;
}

static void reset_detect_locked(uint32_t duration_ms, const char *origin)
{
    if (duration_ms < 1000U) duration_ms = 3200U;
    if (duration_ms > 30000U) duration_ms = 30000U;
    memset(&s_detect, 0, sizeof(s_detect));
    s_detect.active = true;
    s_detect.start_us = esp_timer_get_time();
    s_detect.duration_us = (int64_t)duration_ms * 1000LL;
    s_detect.last_progress_us = 0;
    s_detect.all_heat_stable = true;
    sanitize_origin(origin, s_detect.origin, sizeof(s_detect.origin));
}

static void accumulate_detect_sample_locked(void)
{
    sensor_data_t d;
    sensor_get(&d);
    if (!d.valid || d.sample_count == 0 || d.sample_count == s_detect.last_sample_seq) {
        return;
    }
    s_detect.last_sample_seq = d.sample_count;
    s_detect.sample_count++;
    if (isfinite(d.temp)) {
        s_detect.temp_sum += d.temp;
        s_detect.temp_n++;
    }
    if (isfinite(d.humi)) {
        s_detect.humi_sum += d.humi;
        s_detect.humi_n++;
    }
    if (isfinite(d.press)) {
        s_detect.press_sum += d.press;
        s_detect.press_n++;
    }
    if (d.gas_valid && isfinite(d.rs)) {
        s_detect.rs_sum += d.rs;
        s_detect.rs_n++;
    }
    if (!d.heat_stable) {
        s_detect.all_heat_stable = false;
    }
    aux_gas_data_t aux;
    aux_gas_get(&aux);
    if (aux.scd41.present && aux.scd41.valid) {
        s_detect.co2_sum += aux.scd41.co2_ppm;
        s_detect.co2_n++;
    }
}

static void build_session_json_locked(uint32_t fallback_duration_ms, const char *fallback_origin,
                                      char *out, size_t out_sz)
{
    accumulate_detect_sample_locked();

    /* 如果扫描期间尚未捕获到新采样帧，用当前实时传感读数兜底，避免全 null */
    if (s_detect.sample_count == 0) {
        sensor_data_t d;
        sensor_get(&d);
        aux_gas_data_t aux;
        aux_gas_get(&aux);
        if (d.valid) {
            if (isfinite(d.temp)) { s_detect.temp_sum = d.temp; s_detect.temp_n = 1; }
            if (isfinite(d.humi)) { s_detect.humi_sum = d.humi; s_detect.humi_n = 1; }
            if (isfinite(d.press)) { s_detect.press_sum = d.press; s_detect.press_n = 1; }
            if (d.gas_valid && isfinite(d.rs)) { s_detect.rs_sum = d.rs; s_detect.rs_n = 1; }
            s_detect.all_heat_stable = d.heat_stable;
            s_detect.sample_count = 1;
        }
        if (aux.scd41.present && aux.scd41.valid) {
            s_detect.co2_sum = aux.scd41.co2_ppm;
            s_detect.co2_n = 1;
            if (s_detect.sample_count == 0) s_detect.sample_count = 1;
        }
    }

    char temp[24], humi[24], press[24], rs[24], co2[24];
    if (s_detect.temp_n > 0) snprintf(temp, sizeof(temp), "%.2f", s_detect.temp_sum / s_detect.temp_n);
    else strcpy(temp, "null");
    if (s_detect.humi_n > 0) snprintf(humi, sizeof(humi), "%.2f", s_detect.humi_sum / s_detect.humi_n);
    else strcpy(humi, "null");
    if (s_detect.press_n > 0) snprintf(press, sizeof(press), "%.2f", s_detect.press_sum / s_detect.press_n);
    else strcpy(press, "null");
    if (s_detect.rs_n > 0) snprintf(rs, sizeof(rs), "%.2f", s_detect.rs_sum / s_detect.rs_n);
    else strcpy(rs, "null");
    if (s_detect.co2_n > 0) snprintf(co2, sizeof(co2), "%d", (int)llround(s_detect.co2_sum / s_detect.co2_n));
    else strcpy(co2, "null");

    char origin[16];
    sanitize_origin(s_detect.origin[0] ? s_detect.origin : fallback_origin, origin, sizeof(origin));
    long long dur_ms = s_detect.duration_us > 0 ? (long long)(s_detect.duration_us / 1000LL) : (long long)fallback_duration_ms;

    snprintf(out, out_sz,
             "{\"type\":\"detect.session\",\"origin\":\"%s\",\"duration_ms\":%lld,"
             "\"temp_c\":%s,\"humidity_pct\":%s,\"pressure_hpa\":%s,"
             "\"gas_kohm\":%s,\"co2_ppm\":%s,\"sample_count\":%d,\"heat_stable\":%s}",
             origin, dur_ms, temp, humi, press, rs, co2, s_detect.sample_count,
             s_detect.all_heat_stable ? "true" : "false");
}

static bool step_remote_detect(esp_tls_t *tls)
{
    char msg[360] = {0};
    if (s_lock == NULL || xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return true;
    }
    if (!s_detect.active) {
        xSemaphoreGive(s_lock);
        return true;
    }

    accumulate_detect_sample_locked();
    const int64_t now = esp_timer_get_time();
    const int64_t elapsed = now - s_detect.start_us;

    if (elapsed < s_detect.duration_us) {
        if (now - s_detect.last_progress_us >= RELAY_PROGRESS_US) {
            s_detect.last_progress_us = now;
            double p = (double)elapsed / (double)s_detect.duration_us;
            if (p < 0.0) p = 0.0;
            if (p > 0.98) p = 0.98;
            snprintf(msg, sizeof(msg),
                     "{\"type\":\"detect.progress\",\"progress\":%.3f,\"origin\":\"%s\"}",
                     p, s_detect.origin[0] ? s_detect.origin : "device");
        }
        xSemaphoreGive(s_lock);
        return msg[0] ? ws_send_text(tls, msg) : true;
    }

    /* 正常情况下由 app_ui 的 show_result() 在 duration_ms 到达时统一收尾发 detect.session；
     * 若超额 900ms 仍未收尾（如无 UI 兜底），由中继任务自动完结，避免前端无限等待。 */
    if (elapsed >= s_detect.duration_us + 900000LL) {
        build_session_json_locked((uint32_t)(s_detect.duration_us / 1000LL), s_detect.origin, msg, sizeof(msg));
        s_detect.active = false;
        ESP_LOGI(TAG, "detect fallback finished (%d samples)", s_detect.sample_count);
    }
    xSemaphoreGive(s_lock);
    return msg[0] ? ws_send_text(tls, msg) : true;
}

static void handle_server_text(const char *text)
{
    cJSON *root = cJSON_Parse(text);
    if (root == NULL) {
        return;
    }
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    const cJSON *cmd = cJSON_GetObjectItemCaseSensitive(root, "cmd");

    if (cJSON_IsString(type) && type->valuestring != NULL) {
        if (strcmp(type->valuestring, "viewer") == 0) {
            const cJSON *cnt = cJSON_GetObjectItemCaseSensitive(root, "count");
            if (cJSON_IsNumber(cnt)) {
                s_viewers = cnt->valueint;
            }
            ESP_LOGI(TAG, "H5 viewers: %d", s_viewers);
            ble_debug_send_line(text);
            ESP_LOGI(TAG, "OLF_JSON %s", text);
        } else if (strcmp(type->valuestring, "relay.ready") == 0) {
            const cJSON *cnt = cJSON_GetObjectItemCaseSensitive(root, "viewers");
            if (cJSON_IsNumber(cnt)) {
                s_viewers = cnt->valueint;
            }
            ESP_LOGI(TAG, "relay ready (viewers=%d)", s_viewers);
        } else if (strcmp(type->valuestring, "relay.error") == 0) {
            const cJSON *err = cJSON_GetObjectItemCaseSensitive(root, "error");
            ESP_LOGW(TAG, "relay error: %s", cJSON_IsString(err) ? err->valuestring : "unknown");
            set_last_error(cJSON_IsString(err) ? err->valuestring : "relay_error");
        }
    } else if (cJSON_IsString(cmd) && cmd->valuestring != NULL) {
        const cJSON *origin_js = cJSON_GetObjectItemCaseSensitive(root, "origin");
        char origin[16];
        sanitize_origin(cJSON_IsString(origin_js) ? origin_js->valuestring : "remote",
                        origin, sizeof(origin));

        if (strcmp(cmd->valuestring, "detect.start") == 0) {
            const cJSON *sec = cJSON_GetObjectItemCaseSensitive(root, "seconds");
            double seconds = (cJSON_IsNumber(sec) && isfinite(sec->valuedouble)) ? sec->valuedouble : 3.2;
            if (seconds < 1.0) seconds = 3.2;
            if (seconds > 30.0) seconds = 30.0;
            uint32_t duration_ms = (uint32_t)llround(seconds * 1000.0);

            if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                reset_detect_locked(duration_ms, origin);
                char started_json[128];
                snprintf(started_json, sizeof(started_json),
                         "{\"type\":\"detect.started\",\"duration_ms\":%u,\"origin\":\"%s\"}",
                         (unsigned)duration_ms, origin);
                enqueue_tx_locked(started_json);
                s_pending_req.cmd = CLOUD_DETECT_CMD_START;
                s_pending_req.duration_ms = duration_ms;
                snprintf(s_pending_req.origin, sizeof(s_pending_req.origin), "%s", origin);
                xSemaphoreGive(s_lock);
            }
            ESP_LOGI(TAG, "remote detect.start from %s (%u ms)", origin, (unsigned)duration_ms);
        } else if (strcmp(cmd->valuestring, "detect.cancel") == 0) {
            if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_detect.active = false;
                char cancel_json[96];
                snprintf(cancel_json, sizeof(cancel_json),
                         "{\"type\":\"detect.cancelled\",\"origin\":\"%s\"}", origin);
                enqueue_tx_locked(cancel_json);
                s_pending_req.cmd = CLOUD_DETECT_CMD_CANCEL;
                s_pending_req.duration_ms = 0;
                snprintf(s_pending_req.origin, sizeof(s_pending_req.origin), "%s", origin);
                xSemaphoreGive(s_lock);
            }
            ESP_LOGI(TAG, "remote detect.cancel from %s", origin);
        }
    }

    cJSON_Delete(root);
}

/* 读取并处理一帧来自中继服务端的 WebSocket 帧；连接断开返回 false */
static bool ws_poll_receive(esp_tls_t *tls)
{
    uint8_t hdr[2];
    if (!tls_read_exact(tls, hdr, 2, 2000)) {
        return false;
    }
    const uint8_t opcode = hdr[0] & 0x0FU;
    const bool masked = (hdr[1] & 0x80U) != 0;
    uint64_t plen = hdr[1] & 0x7FU;

    if (plen == 126U) {
        uint8_t ext[2];
        if (!tls_read_exact(tls, ext, 2, 2000)) return false;
        plen = ((uint64_t)ext[0] << 8) | ext[1];
    } else if (plen == 127U) {
        uint8_t ext[8];
        if (!tls_read_exact(tls, ext, 8, 2000)) return false;
        plen = 0;
        for (int i = 0; i < 8; ++i) {
            plen = (plen << 8) | ext[i];
        }
    }

    uint8_t mask[4] = {0};
    if (masked && !tls_read_exact(tls, mask, 4, 2000)) {
        return false;
    }

    uint8_t payload[RELAY_RX_BUF_SIZE];
    if (plen >= sizeof(payload)) {
        /* 丢弃超大帧并断开重建 */
        return false;
    }
    if (plen > 0 && !tls_read_exact(tls, payload, (size_t)plen, 2000)) {
        return false;
    }
    if (masked) {
        for (size_t i = 0; i < (size_t)plen; ++i) {
            payload[i] ^= mask[i & 3U];
        }
    }
    payload[plen] = '\0';

    if (opcode == 0x8U) {
        /* Close 帧 */
        (void)ws_send_frame(tls, 0x8U, NULL, 0);
        return false;
    }
    if (opcode == 0x9U) {
        /* Ping -> 立即回 Pong */
        return ws_send_frame(tls, 0xAU, payload, (size_t)plen);
    }
    if (opcode == 0x1U && plen > 0) {
        handle_server_text((const char *)payload);
    }
    return true;
}

static bool has_incoming_data(esp_tls_t *tls, int wait_ms)
{
    if (esp_tls_get_bytes_avail(tls) > 0) {
        return true;
    }
    int sockfd = -1;
    if (esp_tls_get_conn_sockfd(tls, &sockfd) != ESP_OK || sockfd < 0) {
        return false;
    }
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(sockfd, &rfds);
    struct timeval tv;
    tv.tv_sec = wait_ms / 1000;
    tv.tv_usec = (wait_ms % 1000) * 1000;
    const int ret = select(sockfd + 1, &rfds, NULL, NULL, &tv);
    return ret > 0 && FD_ISSET(sockfd, &rfds);
}

static void cloud_relay_task(void *arg)
{
    (void)arg;
    int backoff_ms = 3000;

    for (;;) {
        if (!wifi_station_is_connected()) {
            s_connected = false;
            s_viewers = 0;
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        char host[64], path[64], token[96];
        uint16_t port = RELAY_DEFAULT_PORT;
        if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE) {
            snprintf(host, sizeof(host), "%s", s_host);
            snprintf(path, sizeof(path), "%s", s_path);
            snprintf(token, sizeof(token), "%s", s_token);
            port = s_port;
            s_reconnect_req = false;
            xSemaphoreGive(s_lock);
        } else {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (token[0] == '\0') {
            set_last_error("token_not_set");
            vTaskDelay(pdMS_TO_TICKS(1500));
            continue;
        }

        ESP_LOGI(TAG, "connecting wss://%s:%u%s (free_int=%u)",
                 host, (unsigned)port, path, (unsigned)esp_get_free_internal_heap_size());

        esp_tls_t *tls = esp_tls_init();
        if (tls == NULL) {
            set_last_error("tls_init_oom");
            vTaskDelay(pdMS_TO_TICKS(backoff_ms));
            continue;
        }

        esp_tls_cfg_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
        cfg.timeout_ms = 10000;

        if (esp_tls_conn_new_sync(host, (int)strlen(host), port, &cfg, tls) != 1) {
            ESP_LOGW(TAG, "TLS connect failed to %s:%u", host, (unsigned)port);
            set_last_error("tls_connect_failed");
            esp_tls_conn_destroy(tls);
            vTaskDelay(pdMS_TO_TICKS(backoff_ms));
            backoff_ms = backoff_ms < 10000 ? backoff_ms + 2000 : 10000;
            continue;
        }

        if (!ws_handshake(tls, host, port, path, token)) {
            esp_tls_conn_destroy(tls);
            vTaskDelay(pdMS_TO_TICKS(backoff_ms));
            backoff_ms = backoff_ms < 10000 ? backoff_ms + 2000 : 10000;
            continue;
        }

        backoff_ms = 3000;
        s_connected = true;
        set_last_error("");
        ESP_LOGI(TAG, "WSS connected (free_int=%u)", (unsigned)esp_get_free_internal_heap_size());

        const esp_app_desc_t *desc = esp_app_get_description();
        char hello[160];
        snprintf(hello, sizeof(hello),
                 "{\"type\":\"hello\",\"device\":\"Olfaction-ESP32\",\"fw\":\"%s\",\"interval_ms\":1000}",
                 desc ? desc->version : "1.0.0");
        bool alive = ws_send_text(tls, hello);

        int64_t last_sensor_us = 0;
        int64_t last_ping_us = esp_timer_get_time();

        while (alive && wifi_station_is_connected() && !s_reconnect_req) {
            if (has_incoming_data(tls, RELAY_POLL_MS)) {
                if (!ws_poll_receive(tls)) {
                    alive = false;
                    break;
                }
            }

            /* 优先即时发送出站事件队列（detect.started / detect.session / detect.cancelled） */
            char queued_msg[RELAY_TX_ITEM_SIZE];
            while (alive && dequeue_tx(queued_msg, sizeof(queued_msg))) {
                if (!ws_send_text(tls, queued_msg)) {
                    alive = false;
                    break;
                }
            }
            if (!alive) break;

            if (!step_remote_detect(tls)) {
                alive = false;
                break;
            }

            const int64_t now = esp_timer_get_time();
            if (now - last_sensor_us >= (int64_t)RELAY_SENSOR_MS * 1000LL) {
                last_sensor_us = now;
                static char json[960];
                if (services_format_sensor_json(json, sizeof(json)) > 0) {
                    if (!ws_send_text(tls, json)) {
                        alive = false;
                        break;
                    }
                }
            }

            if (now - last_ping_us >= (int64_t)RELAY_PING_MS * 1000LL) {
                last_ping_us = now;
                if (!ws_send_frame(tls, 0x9U, NULL, 0)) {
                    alive = false;
                    break;
                }
            }
        }

        s_connected = false;
        s_viewers = 0;
        if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
            s_detect.active = false;
            s_tx_head = 0;
            s_tx_tail = 0;
            s_tx_count = 0;
            xSemaphoreGive(s_lock);
        }
        (void)ws_send_frame(tls, 0x8U, NULL, 0);
        esp_tls_conn_destroy(tls);
        ESP_LOGW(TAG, "WSS disconnected, will retry in %d ms", backoff_ms);
        vTaskDelay(pdMS_TO_TICKS(backoff_ms));
    }
}

esp_err_t cloud_relay_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    load_config();

    if (xTaskCreate(cloud_relay_task, "cloud_relay", RELAY_TASK_STACK,
                    NULL, RELAY_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "cloud_relay task create failed");
        return ESP_ERR_NO_MEM;
    }
    s_inited = true;
    ESP_LOGI(TAG, "cloud relay ready (host=%s:%u%s, token=%s)",
             s_host, (unsigned)s_port, s_path, s_token[0] ? "set" : "empty");
    return ESP_OK;
}

esp_err_t cloud_relay_set_config(const char *token, const char *host, uint16_t port, const char *path)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    if (token != NULL) {
        snprintf(s_token, sizeof(s_token), "%s", token);
    }
    if (host != NULL && host[0] != '\0') {
        snprintf(s_host, sizeof(s_host), "%s", host);
    }
    if (port > 0) {
        s_port = port;
    }
    if (path != NULL && path[0] != '\0') {
        snprintf(s_path, sizeof(s_path), "%s", path);
    }
    save_config();
    s_reconnect_req = true;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "relay config updated (host=%s:%u%s, token=%s)",
             s_host, (unsigned)s_port, s_path, s_token[0] ? "set" : "empty");
    return ESP_OK;
}

void cloud_relay_on_wifi_changed(void)
{
    s_reconnect_req = true;
}

bool cloud_relay_poll_detect_req(cloud_detect_req_t *out)
{
    if (out == NULL || s_lock == NULL) return false;
    bool got = false;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (s_pending_req.cmd != CLOUD_DETECT_CMD_NONE) {
            *out = s_pending_req;
            memset(&s_pending_req, 0, sizeof(s_pending_req));
            got = true;
        }
        xSemaphoreGive(s_lock);
    }
    return got;
}

void cloud_relay_notify_detect_start(uint32_t duration_ms, const char *origin, bool emit_started)
{
    if (s_lock == NULL) return;
    if (duration_ms < 1000U) duration_ms = 3200U;
    if (duration_ms > 30000U) duration_ms = 30000U;
    char safe_origin[16];
    sanitize_origin(origin, safe_origin, sizeof(safe_origin));

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        reset_detect_locked(duration_ms, safe_origin);
        if (emit_started && s_connected) {
            char started_json[128];
            snprintf(started_json, sizeof(started_json),
                     "{\"type\":\"detect.started\",\"duration_ms\":%u,\"origin\":\"%s\"}",
                     (unsigned)duration_ms, safe_origin);
            enqueue_tx_locked(started_json);
        }
        xSemaphoreGive(s_lock);
    }
}

void cloud_relay_notify_detect_finish(uint32_t duration_ms, const char *origin)
{
    if (s_lock == NULL) return;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(80)) == pdTRUE) {
        if (s_connected) {
            char session_json[360];
            build_session_json_locked(duration_ms ? duration_ms : 3200U, origin,
                                      session_json, sizeof(session_json));
            enqueue_tx_locked(session_json);
        }
        s_detect.active = false;
        xSemaphoreGive(s_lock);
    }
}

void cloud_relay_notify_detect_cancel(const char *origin)
{
    if (s_lock == NULL) return;
    char safe_origin[16];
    sanitize_origin(origin, safe_origin, sizeof(safe_origin));
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_detect.active = false;
        if (s_connected) {
            char cancel_json[96];
            snprintf(cancel_json, sizeof(cancel_json),
                     "{\"type\":\"detect.cancelled\",\"origin\":\"%s\"}", safe_origin);
            enqueue_tx_locked(cancel_json);
        }
        xSemaphoreGive(s_lock);
    }
}

void cloud_relay_notify_local_session(float temp_c, float humi_pct, float press_hpa,
                                      float rs_kohm, bool has_co2, uint16_t co2_ppm,
                                      bool heat_stable)
{
    if (!s_connected || s_lock == NULL) {
        return;
    }
    char temp[24], humi[24], press[24], rs[24], co2[24];
    if (isfinite(temp_c)) snprintf(temp, sizeof(temp), "%.2f", temp_c);
    else strcpy(temp, "null");
    if (isfinite(humi_pct)) snprintf(humi, sizeof(humi), "%.2f", humi_pct);
    else strcpy(humi, "null");
    if (isfinite(press_hpa)) snprintf(press, sizeof(press), "%.2f", press_hpa);
    else strcpy(press, "null");
    if (isfinite(rs_kohm)) snprintf(rs, sizeof(rs), "%.2f", rs_kohm);
    else strcpy(rs, "null");
    if (has_co2) snprintf(co2, sizeof(co2), "%u", (unsigned)co2_ppm);
    else strcpy(co2, "null");

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        char json[360];
        snprintf(json, sizeof(json),
                 "{\"type\":\"detect.session\",\"origin\":\"device\",\"duration_ms\":3200,"
                 "\"temp_c\":%s,\"humidity_pct\":%s,\"pressure_hpa\":%s,"
                 "\"gas_kohm\":%s,\"co2_ppm\":%s,\"sample_count\":1,\"heat_stable\":%s}",
                 temp, humi, press, rs, co2, heat_stable ? "true" : "false");
        enqueue_tx_locked(json);
        xSemaphoreGive(s_lock);
    }
}

bool cloud_relay_is_connected(void)
{
    return s_connected;
}

bool cloud_relay_has_token(void)
{
    return s_token[0] != '\0';
}

int cloud_relay_viewer_count(void)
{
    return s_viewers;
}

void cloud_relay_status_json(char *out, size_t len)
{
    if (out == NULL || len == 0) {
        return;
    }
    char host[64] = "", path[64] = "", err[64] = "";
    uint16_t port = RELAY_DEFAULT_PORT;
    bool has_tok = false;
    if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        snprintf(host, sizeof(host), "%s", s_host);
        snprintf(path, sizeof(path), "%s", s_path);
        snprintf(err, sizeof(err), "%s", s_last_error);
        port = s_port;
        has_tok = s_token[0] != '\0';
        xSemaphoreGive(s_lock);
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        snprintf(out, len, "{\"type\":\"relay\",\"connected\":%s}", s_connected ? "true" : "false");
        return;
    }
    cJSON_AddStringToObject(root, "type", "relay");
    cJSON_AddBoolToObject(root, "connected", s_connected);
    cJSON_AddBoolToObject(root, "token_set", has_tok);
    cJSON_AddStringToObject(root, "host", host);
    cJSON_AddNumberToObject(root, "port", port);
    cJSON_AddStringToObject(root, "path", path);
    cJSON_AddNumberToObject(root, "viewers", s_viewers);
    cJSON_AddStringToObject(root, "error", err);

    char *text = cJSON_PrintUnformatted(root);
    if (text != NULL) {
        snprintf(out, len, "%s", text);
        cJSON_free(text);
    }
    cJSON_Delete(root);
}
