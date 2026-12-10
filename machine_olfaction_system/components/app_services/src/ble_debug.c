#include "ble_debug.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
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
        char command[64] = {0};
        uint16_t len = 0;
        int rc = ble_hs_mbuf_to_flat(ctxt->om, command, sizeof(command) - 1, &len);
        if (rc != 0) return BLE_ATT_ERR_UNLIKELY;
        command[len] = '\0';
        ESP_LOGI(TAG, "BLE RX: %s", command);
        return 0;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        /* 诊断用：上位机在服务发现阶段若来读本特征，这里能看到 */
        ESP_LOGI(TAG, "BLE RX: read FFE1 (attr=%u)", (unsigned)attr_handle);
        return BLE_ATT_ERR_UNLIKELY;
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

static void ble_send_line(const char *line)
{
    if (!s_connected || !s_notify_enabled || s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    size_t total = strlen(line);
    size_t offset = 0;
    uint16_t mtu = ble_att_mtu(s_conn_handle);
    size_t chunk = mtu > 3 ? (size_t)(mtu - 3) : 20;
    if (chunk < 20) chunk = 20;
    while (offset < total) {
        size_t part = total - offset;
        if (part > chunk) part = chunk;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(line + offset, part);
        if (om == NULL) {
            ESP_LOGW(TAG, "BLE notify alloc failed");
            return;
        }
        int rc = ble_gatts_notify_custom(s_conn_handle, s_char_val_handle, om);
        if (rc != 0) {
            ESP_LOGW(TAG, "BLE notify failed: %d", rc);
            return;
        }
        offset += part;
        if (offset < total) vTaskDelay(pdMS_TO_TICKS(8));
    }
}
static void ble_send_hello(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    char line[192];
    snprintf(line, sizeof(line),
             "{\"type\":\"hello\",\"device\":\"%s\",\"fw\":\"%s\",\"interval_ms\":1000}\n",
             BLE_DEBUG_DEVICE_NAME, app ? app->version : "unknown");
    ble_send_line(line);
}

static void ble_debug_data_task(void *arg)
{
    (void)arg;
    char temp[24], humi[24], press[24], rs[24];
    for (;;) {
        if (s_connected && s_notify_enabled) {
            sensor_data_t d;
            sensor_get(&d);

            if (d.valid && isfinite(d.temp)) snprintf(temp, sizeof(temp), "%.2f", d.temp);
            else strcpy(temp, "null");
            if (d.valid && isfinite(d.humi)) snprintf(humi, sizeof(humi), "%.2f", d.humi);
            else strcpy(humi, "null");
            if (d.valid && isfinite(d.press)) snprintf(press, sizeof(press), "%.2f", d.press);
            else strcpy(press, "null");
            if (d.gas_valid && isfinite(d.rs)) snprintf(rs, sizeof(rs), "%.2f", d.rs);
            else strcpy(rs, "null");

            char line[320];
            snprintf(line, sizeof(line),
                     "{\"type\":\"sensor\",\"ms\":%lld,\"temp_c\":%s,\"humidity_pct\":%s,"
                     "\"pressure_hpa\":%s,\"gas_kohm\":%s,\"valid\":%s,\"gas_valid\":%s,"
                     "\"present\":%s,\"chip_id\":%u,\"variant_id\":%u,\"sample\":%lu}\n",
                     (long long)(esp_timer_get_time() / 1000), temp, humi, press, rs,
                     d.valid ? "true" : "false", d.gas_valid ? "true" : "false",
                     d.present ? "true" : "false", (unsigned)d.chip_id,
                     (unsigned)d.variant_id, (unsigned long)d.sample_count);
            ble_send_line(line);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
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
