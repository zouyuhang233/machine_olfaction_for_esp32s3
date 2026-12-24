#include "ble_debug.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "cmd.h"
#include "services.h"

static const char *TAG = "ble_debug";

#define BLE_DEBUG_SERVICE_UUID  0xFFE0
#define BLE_DEBUG_CHAR_UUID     0xFFE1
#define BLE_DEBUG_MTU           247
#define BLE_DEBUG_TASK_STACK    4096
#define BLE_DEBUG_TASK_PRIO     4
#define BLE_HOST_TASK_STACK     4096

static const ble_uuid16_t s_service_uuid = BLE_UUID16_INIT(BLE_DEBUG_SERVICE_UUID);
static const ble_uuid16_t s_char_uuid = BLE_UUID16_INIT(BLE_DEBUG_CHAR_UUID);

static volatile bool s_enabled;
static volatile bool s_synced;
static volatile bool s_connected;
static volatile bool s_notify_enabled;
static uint8_t s_own_addr_type;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_char_val_handle;

static int ble_gap_event(struct ble_gap_event *event, void *arg);
static void ble_advertise(void);

static int ble_gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        const char *reply = BLE_DEBUG_DEVICE_NAME "\n";
        int rc = os_mbuf_append(ctxt->om, reply, strlen(reply));
        return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        char command[192] = {0};
        uint16_t len = 0;
        int rc = ble_hs_mbuf_to_flat(ctxt->om, command, sizeof(command) - 1, &len);
        if (rc != 0) return BLE_ATT_ERR_UNLIKELY;
        command[len] = '\0';
        ESP_LOGI(TAG, "BLE RX: %s", command);
        (void)cmd_submit_line(command);
        return 0;
    }
    ESP_LOGW(TAG, "BLE RX: unexpected access op=%d attr=%u",
             (int)ctxt->op, (unsigned)attr_handle);
    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_gatt_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_service_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_char_uuid.u,
                .access_cb = ble_gatt_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_char_val_handle,
            },
            {0},
        },
    },
    {0},
};

/* 一帧 JSON 会被拆成多个 notify 分片；传感器任务和命令任务都会调用这里，
 * 没有锁时两条消息的分片会互相插进去（上位机就会看到
 * "…scd41_temp_c":22.2{"type":"ack"… 这种被劈开的内容）。 */
static SemaphoreHandle_t s_tx_lock;

static void ble_send_line_locked(const char *line, uint16_t conn_handle)
{
    if (!s_connected || !s_notify_enabled || s_conn_handle != conn_handle) {
        return;
    }
    size_t total = strlen(line);
    size_t offset = 0;
    uint16_t mtu = ble_att_mtu(conn_handle);
    size_t chunk = mtu > 3 ? (size_t)(mtu - 3) : 20;
    if (chunk < 20) chunk = 20;
    while (offset < total) {
        /* 等锁/分片延时期间可能已经断连或换了连接，旧 handle 不能再发 */
        if (!s_connected || !s_notify_enabled || s_conn_handle != conn_handle) {
            return;
        }
        size_t part = total - offset;
        if (part > chunk) part = chunk;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(line + offset, part);
        if (om == NULL) {
            ESP_LOGW(TAG, "BLE notify alloc failed (offset=%u/%u, heap_in=%u)",
                     (unsigned)offset, (unsigned)total,
                     (unsigned)esp_get_free_internal_heap_size());
            return;
        }
        int rc = ble_gatts_notify_custom(conn_handle, s_char_val_handle, om);
        if (rc != 0) {
            ESP_LOGW(TAG, "BLE notify failed: %d", rc);
            return;
        }
        offset += part;
        if (offset < total) vTaskDelay(pdMS_TO_TICKS(8));
    }
}

static void ble_send_line(const char *line)
{
    if (!s_connected || !s_notify_enabled || s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    if (s_tx_lock == NULL ||
        xSemaphoreTake(s_tx_lock, pdMS_TO_TICKS(300)) != pdTRUE) {
        ESP_LOGW(TAG, "BLE 发送忙，丢弃一帧");
        return;
    }
    /* 拿锁期间连接状态可能已变化，必须复查后再取 handle */
    uint16_t conn_handle = s_conn_handle;
    if (!s_connected || !s_notify_enabled || conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        xSemaphoreGive(s_tx_lock);
        return;
    }
    ble_send_line_locked(line, conn_handle);
    xSemaphoreGive(s_tx_lock);
}
static void ble_send_hello(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    char line[256];
    snprintf(line, sizeof(line),
             "{\"type\":\"hello\",\"device\":\"%s\",\"fw\":\"%s\",\"interval_ms\":1000,\"heater_profile\":\"%s\"}\n",
             BLE_DEBUG_DEVICE_NAME, app ? app->version : "unknown",
             sensor_heater_profile_name(sensor_heater_profile()));
    ble_send_line(line);
}

static void ble_debug_data_task(void *arg)
{
    (void)arg;
    static char line[960];
    uint32_t last_sample_count = 0;
    int64_t last_tx_us = 0;

    for (;;) {
        if (s_connected && s_notify_enabled) {
            sensor_data_t d;
            sensor_get(&d);
            const int64_t now = esp_timer_get_time();
            const bool new_frame = (d.sample_count != 0 && d.sample_count != last_sample_count);
            const bool heartbeat = (last_tx_us == 0 || (now - last_tx_us) >= 2000000LL);
            if (new_frame || heartbeat) {
                size_t n = services_format_sensor_json(line, sizeof(line) - 2);
                if (n > 0) {
                    line[n] = '\n';
                    line[n + 1] = '\0';
                    ble_send_line(line);
                    last_sample_count = d.sample_count;
                    last_tx_us = now;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        } else {
            last_tx_us = 0;
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
}

static void ble_advertise(void)
{
    if (!s_enabled || !s_synced || s_connected) return;

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids16 = (ble_uuid16_t[]) { BLE_UUID16_INIT(BLE_DEBUG_SERVICE_UUID) };
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;
    fields.name = (const uint8_t *)BLE_DEBUG_DEVICE_NAME;
    fields.name_len = strlen(BLE_DEBUG_DEVICE_NAME);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE adv fields failed: %d", rc);
        return;
    }

    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_FAST_INTERVAL1_MIN;
    params.itvl_max = BLE_GAP_ADV_FAST_INTERVAL1_MAX;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, ble_gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "BLE adv start failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "BLE advertising as %s", BLE_DEBUG_DEVICE_NAME);
    }
}

static int ble_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_connected = true;
            s_notify_enabled = false;
            ESP_LOGI(TAG, "BLE connected, conn=%u", (unsigned)s_conn_handle);
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(s_conn_handle, &desc) == 0) {
                ESP_LOGI(TAG, "BLE conn desc: itvl=%u latency=%u timeout=%u ms peer=%02x:%02x:%02x:%02x:%02x:%02x",
                         (unsigned)desc.conn_itvl,
                         (unsigned)desc.conn_latency,
                         (unsigned)(desc.supervision_timeout * 10U),
                         desc.peer_id_addr.val[5], desc.peer_id_addr.val[4],
                         desc.peer_id_addr.val[3], desc.peer_id_addr.val[2],
                         desc.peer_id_addr.val[1], desc.peer_id_addr.val[0]);
            }
        } else {
            ESP_LOGW(TAG, "BLE connect failed: %d", event->connect.status);
            ble_advertise();
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "BLE disconnected, reason=%d", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_connected = false;
        s_notify_enabled = false;
        ble_advertise();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        ble_advertise();
        return 0;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_char_val_handle) {
            s_notify_enabled = event->subscribe.cur_notify;
            ESP_LOGI(TAG, "BLE notify %s", s_notify_enabled ? "enabled" : "disabled");
            if (s_notify_enabled) ble_send_hello();
        }
        return 0;
    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "BLE MTU=%u", (unsigned)event->mtu.value);
        return 0;
    default:
        return 0;
    }
}

static void ble_on_sync(void)
{
    int rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "BLE address infer failed: %d", rc);
        return;
    }
    s_synced = true;
    ESP_LOGI(TAG, "BLE synced");
    ble_advertise();
}

static void ble_on_reset(int reason)
{
    s_synced = false;
    s_connected = false;
    s_notify_enabled = false;
    ESP_LOGW(TAG, "BLE reset: %d", reason);
}

static void ble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_debug_init(void)
{
    /* 在任何任务/回调可能发送之前创建，避免并发惰性初始化出两把锁 */
    if (s_tx_lock == NULL) {
        s_tx_lock = xSemaphoreCreateMutex();
        if (s_tx_lock == NULL) {
            ESP_LOGE(TAG, "BLE TX mutex create failed");
            return;
        }
    }

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return;
    }

    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_att_set_preferred_mtu(BLE_DEBUG_MTU);

    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(s_gatt_services);
    if (rc == 0) rc = ble_gatts_add_svcs(s_gatt_services);
    if (rc != 0) {
        ESP_LOGE(TAG, "BLE GATT registration failed: %d", rc);
        return;
    }

    rc = ble_svc_gap_device_name_set(BLE_DEBUG_DEVICE_NAME);
    if (rc != 0) {
        ESP_LOGW(TAG, "BLE device name set failed: %d", rc);
    }

    nimble_port_freertos_init(ble_host_task);
    if (xTaskCreate(ble_debug_data_task, "ble_debug_data", BLE_DEBUG_TASK_STACK,
                    NULL, BLE_DEBUG_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "BLE data task create failed");
    }
    ESP_LOGI(TAG, "BLE debug service initialized: FFE0/FFE1");
}

void ble_debug_set_enabled(bool enabled)
{
    s_enabled = enabled;
    if (enabled) {
        ble_advertise();
    } else {
        if (s_synced) (void)ble_gap_adv_stop();
        if (s_connected && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            (void)ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        ESP_LOGI(TAG, "BLE advertising disabled");
    }
}

bool ble_debug_is_connected(void)
{
    return s_connected;
}

const char *ble_debug_device_name(void)
{
    return BLE_DEBUG_DEVICE_NAME;
}

void ble_debug_send_line(const char *line)
{
    if (line == NULL || line[0] == '\0') {
        return;
    }
    size_t len = strlen(line);
    if (line[len - 1] == '\n') {
        ble_send_line(line);
        return;
    }
    char buf[384];
    if (len + 2 <= sizeof(buf)) {
        memcpy(buf, line, len);
        buf[len] = '\n';
        buf[len + 1] = '\0';
        ble_send_line(buf);
    } else {
        ble_send_line(line);
        ble_send_line("\n");
    }
}
