# 设备 / 中继 / 网页协议

> 本页描述当前线上实现的链路：ESP32-S3 通过 **WSS（WebSocket over TCP）** 连到中继，H5 通过同源 WebSocket 接入，上位机轮询在线状态。蓝牙与 Wi-Fi 配网不在这条链路里。

## 1. 拓扑

```text
ESP32-S3 ──WSS /host-h5/device?token=…──► nginx ──► relay 127.0.0.1:3015
                                                        ▲
H5 页面 ──WSS /host-h5/ws───────────────────────────────┤
H5 / 上位机 ──GET /host-h5/api/presence─────────────────┘
```

| 端点 | 方向 | 用途 |
|---|---|---|
| `wss://zouyuhang.online/host-h5/device` | 设备 → 中继 | 设备注册、1 Hz 上报、接收指令 |
| `wss://zouyuhang.online/host-h5/ws` | H5 → 中继 | 网页实时数据与指令 |
| `GET /host-h5/api/presence` | 任意 → 中继 | 设备在线状态、网页连接数与数据库状态 |
| `GET /host-h5/api/health` | 任意 → 中继 | 探活与 `dbReady` 状态 |
| `GET /host-h5/api/stats` | 任意 → 中继 | 数据库传感器条数与检测记录统计 |
| `GET /host-h5/api/readings?minutes=60&limit=1800` | H5 → 中继 | 查询 MySQL 历史传感器曲线（超点数自动抽稀） |
| `GET /host-h5/api/export.csv?minutes=60` | 任意 → 中继 | 导出指定时间窗传感器 CSV 数据集 |
| `GET/POST/PATCH/DELETE /host-h5/api/sessions` | H5 → 中继 | 云端 MySQL 检测记录读写、删除与跨端同步 |

## 2. 设备连接

```text
URL:    wss://zouyuhang.online/host-h5/device
Header: X-Relay-Token: <token>
```

- token 在服务器 `/opt/host-h5-relay/relay.env`，不要写进仓库。
- 也兼容 `?token=...` 查询参数，但会把 token 写进 nginx access log，**不建议**。
- 连接成功后中继下发：

```json
{"type":"relay.ready","id":"Olfaction-ESP32","time":"2026-12-10T13:42:45.795Z","viewers":0}
```

- 同一时间只保留一个设备连接；新连接会替换旧连接（旧连接关闭码 `4002`）。
- WebSocket 层有心跳（服务端 30 秒 ping），断线后设备应自动重连。

## 3. 设备 → 中继

### 3.1 `hello`

```json
{"type":"hello","device":"Olfaction-ESP32","fw":"1.0.0","interval_ms":1000}
```

### 3.2 `sensor`（1 Hz）

```json
{"type":"sensor","ms":12345,"temp_c":27.25,"humidity_pct":56.67,"pressure_hpa":1009.05,
 "gas_kohm":32.5,"valid":true,"gas_valid":true,"heat_stable":true,"present":true,
 "chip_id":97,"variant_id":2,"sample":42}
```

不可用字段用 `null`；`heat_stable=false` 表示 BME690 还在预热。

### 3.3 检测过程（可选）

```json
{"type":"detect.progress","progress":0.34}
{"type":"detect.session","duration_ms":3200,"temp_c":21.33,"humidity_pct":65.58,"pressure_hpa":1014.34,"gas_kohm":55.8,"co2_ppm":1509,"sample_count":3,"heat_stable":true}
{"type":"detect.result","food_class":"meat","freshness":"fresh","confidence":0.86,"score":0.24,"model":"tm-v1"}
```

`food_class`：`meat` / `fruit` / `vegetable`；`freshness`：`fresh` / `ok` / `spoiled`。

中继把设备的每一行原样转发给所有网页；`sensor` 自动落库到 MySQL `sensor_readings` 并缓存最后一条；`detect.session` 自动落库到 `detect_sessions`。

## 4. 中继 → 设备

### 4.1 网页接入/离开

```json
{"type":"viewer","state":"connected","count":1}
{"type":"viewer","state":"idle","count":0}
```

设备可以把这条消息转给上位机，用于确认「有网页接上来了」。

### 4.2 网页下发的指令（原样转发）

```json
{"cmd":"detect.start","seconds":3.2}
{"cmd":"detect.cancel"}
```

后续可扩展 `fan.set`、`audio.set` 等，中继不解析业务指令，只做校验与转发。

## 5. 网页 ↔ 中继

- 网页连上 `/host-h5/ws` 后先收到：

```json
{"type":"presence","ok":true,"device":{"online":true,"id":"Olfaction-ESP32","since":1796910234512,"lastSeen":1796910267545},"viewers":1}
```

- 随后收到设备转发的 `sensor` / `detect.*` 行；新接入时会先补发最后一条 `sensor`。
- 网页发 `{"type":"viewer.hello","client":"h5"}` 仅用于标识；其余 JSON 会转发给设备。
- 设备离线时网页发指令会收到 `{"type":"relay.error","error":"device_offline"}`。

## 6. 在线状态 API（上位机）

`GET /host-h5/api/presence`

```json
{
  "ok": true,
  "now": 1796910267800,
  "device": {
    "online": true,
    "id": "Olfaction-ESP32",
    "since": 1796910234512,
    "lastSeen": 1796910267545,
    "remote": "127.0.0.1"
  },
  "viewers": 1,
  "viewerSince": 1796910252230,
  "lastViewerAt": 1796910252230
}
```

- `device.online`：设备当前是否连着中继（Wi-Fi 已配好）。
- `viewers`：当前网页连接数；`> 0` 表示有 H5 接入。
- 上位机轮询示例：

```python
import requests, time

while True:
    s = requests.get("https://zouyuhang.online/host-h5/api/presence", timeout=5).json()
    print("设备在线" if s["device"]["online"] else "设备离线",
          "网页连接数", s["viewers"])
    time.sleep(2)
```

## 7. 固件参考实现（ESP-IDF）

`esp_websocket_client` 支持 `wss`；下面只保留关键路径，实际工程里 token 应放 NVS。

```c
#include "esp_websocket_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

static esp_websocket_client_handle_t s_ws;

static void ws_send_line(const char *line)
{
    if (s_ws && esp_websocket_client_is_connected(s_ws)) {
        esp_websocket_client_send_text(s_ws, line, strlen(line), portMAX_DELAY);
    }
}

static void ws_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_websocket_event_data_t *event = (esp_websocket_event_data_t *)data;

    if (id == WEBSOCKET_EVENT_CONNECTED) {
        ws_send_line("{\"type\":\"hello\",\"device\":\"Olfaction-ESP32\",\"fw\":\"1.0.0\",\"interval_ms\":1000}");
        /* 启动 1 Hz 采样定时器，按 sensor 行发送 */
    } else if (id == WEBSOCKET_EVENT_DATA && event->op_code == 0x1) {
        cJSON *root = cJSON_ParseWithLength(event->data_ptr, event->data_len);
        if (!root) return;
        const cJSON *cmd = cJSON_GetObjectItem(root, "cmd");
        if (cJSON_IsString(cmd) && strcmp(cmd->valuestring, "detect.start") == 0) {
            /* 开始 3.2 秒采样，期间发 detect.progress，结束发 detect.result */
        }
        cJSON_Delete(root);
    } else if (id == WEBSOCKET_EVENT_DISCONNECTED) {
        /* 交给 esp_websocket_client 的 reconnect_timeout_ms 自动重连 */
    }
}

void net_ws_start(const char *token)
{
    esp_websocket_client_config_t cfg = {
        .uri = "wss://zouyuhang.online/host-h5/device",
        .crt_bundle_attach = esp_crt_bundle_attach,   // 需要开启证书 bundle
        .reconnect_timeout_ms = 5000,
        .network_timeout_ms = 10000,
    };
    char headers[160];
    snprintf(headers, sizeof(headers), "X-Relay-Token: %s\r\n", token);
    cfg.headers = headers;

    s_ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event_handler, NULL);
    esp_websocket_client_start(s_ws);
}
```

注意事项：

1. 设备连上 Wi-Fi 后再启动 WebSocket；断线由 `esp_websocket_client` 重连。
2. 采样 1 Hz，单行 JSON 控制在 1 KB 内；`sensor` 字段与第三节一致。
3. 中继会转发网页指令，设备需要处理 `detect.start` / `detect.cancel`；不处理时网页会在 3 秒后显示「未收到判定」。
4. 生产环境不要 `skip_cert_common_name_check`；测试阶段可临时放宽，但不要提交。

## 8. 运维与安全

- 中继：`systemctl status host-h5-relay`、`journalctl -u host-h5-relay -f`。
- token 轮换：编辑 `/opt/host-h5-relay/relay.env` 后 `systemctl restart host-h5-relay`，同时更新设备 NVS。
- 设备连接用 WSS + token；网页连接没有单独鉴权，但只暴露状态与传感器数据，不落库。
- 如果以后设备改为公网裸 TCP，需要在服务器加 TCP→WebSocket 桥接；当前用 WSS 是为了复用 443、免开新端口、并且浏览器能直接连。
