# 食物新鲜度 · Web 控制台

ESP32-S3 机器嗅觉终端的 H5 控制台。**不做蓝牙配对、不做 Wi-Fi 配网**：Wi-Fi 由上位机配置，设备联网后通过 TCP/WebSocket 接到中继；H5 自动发现设备在线并接入，上位机也能从在线状态接口看到「有网页接上来了」。

在线地址：**https://zouyuhang.online/host-h5/**

页面底色是毛玻璃：大幅柔光色块透过半透明应用层，卡片再叠加一层磨砂；浅色/深色各一套配色，桌面端手机框内外都能看到玻璃背景。

![设备在线](docs/01-live-device.png)

## 工作方式

```text
              Wi-Fi 由上位机配置
 ESP32-S3 ──────────────────────────┐
        │ WSS（TCP） /host-h5/device │
        ▼                            │
 中继服务（8.134.127.141:3015）◄──────┘
   ▲                 ▲
   │ WSS /host-h5/ws  │ GET /host-h5/api/presence
   │                 │
 H5 页面            上位机 / 其它客户端
```

1. 上位机把 Wi-Fi 账号写进设备，设备联网。
2. 设备用 `wss://zouyuhang.online/host-h5/device` 连到中继，带上设备 token，开始 1 Hz 上报 `hello` / `sensor`。
3. H5 每 2.5 秒查一次 `/host-h5/api/presence`；看到 `device.online = true` 就自动连 `/host-h5/ws`，切到实时数据。
4. 中继记录网页连接数，`presence.viewers > 0` 即「有网页接上来了」；同时向设备推送 `{"type":"viewer","state":"connected","count":1}`，上位机通过串口/自身通道就能知道。
5. 设备掉线时 H5 自动退回演示数据并标明「设备未联网」，设备重新上线后再自动接回实时数据。

浏览器不能直接开裸 TCP，所以设备侧是 WebSocket over TCP（WSS）；语义仍是长连接 + JSON 行，和 TCP 服务端写法一致。

## 页面

| 页面 | 内容 |
|---|---|
| 设备 | 实时温湿度、气压、气体阻值，气味羽流，数据源/设备状态/更新周期，快捷入口 |
| 监测 | 气体/温度/湿度/气压切换，1 分钟/5 分钟/本次，自动量程曲线、拖动读数、统计 |
| 检测 | 3.2 秒采样、环形进度、本机记录、判定结果（含置信度） |
| 设置 | 深浅主题、数据源与设备状态、Wi-Fi 由上位机配置的说明、诊断日志、清空记录 |

采样时圆环会整体发光，外侧的粒子被向环内吸入；进度越靠后吸力越强，结束后粒子自然消散：

![检测粒子](docs/06-detect-particles.png)

| 实时曲线 | 检测结果 |
|---|---|
| ![监测](docs/02-live-monitor.png) | ![检测](docs/03-live-detect.png) |

| 设置 | 设备离线时的演示数据 |
|---|---|
| ![设置](docs/04-live-settings.png) | ![演示](docs/05-demo-device.png) |

> 截图里的设备数据由测试用模拟终端产生；设备离线时页面会切换成本机演示数据，并一直带「演示」标记。

## 在线状态接口

`GET https://zouyuhang.online/host-h5/api/presence`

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

- `device.online`：单片机是否连在中继上（即 Wi-Fi 已配好并在线）。
- `viewers`：当前网页连接数；`> 0` 表示有 H5 接入了设备。
- 上位机每 2–3 秒轮询一次即可，无需鉴权（只返回在线状态，不含业务数据）。
- `GET /host-h5/api/health` 用于探活。

## 设备接入

设备端只需要一个 WebSocket 客户端（ESP-IDF 的 `esp_websocket_client` 支持 `wss`）：

```text
wss://zouyuhang.online/host-h5/device
Header: X-Relay-Token: <token>
```

连接后发 `hello`，然后每秒发一行 `sensor` JSON；收到的 `viewer` / `detect.*` 指令按协议处理。完整字段、示例和固件参考代码见 [PROTOCOL.md](PROTOCOL.md)。

Token 在服务器 `/opt/host-h5-relay/relay.env`（`RELAY_TOKEN=...`，权限 600）。换 token 后执行：

```bash
systemctl restart host-h5-relay
```

## 部署（已生效）

| 项 | 位置 |
|---|---|
| H5 静态文件 | `/var/www/host-h5` |
| 中继代码 | `/opt/host-h5-relay`（`server.js`、`node_modules/ws`） |
| 中继服务 | `systemctl status host-h5-relay`，监听 `127.0.0.1:3015` |
| Nginx | `/etc/nginx/conf.d/ridge-guardian.conf` 内 `/host-h5/api/`、`/host-h5/ws`、`/host-h5/device` 反代到 3015，其余走静态 |
| 配置备份 | `ridge-guardian.conf.bak-host-h5-*` |
| 证书 | Let's Encrypt，`zouyuhang.online`，有效期到 2027-03-04 |

中继源码也在本仓库 [`relay/`](relay) 里，方便以后改协议；部署时只上传 `server.js` / `package.json` / service，不要放到网站根目录。

## 本地开发

```bat
cd 食物新鲜度网页端
start.cmd
```

本地只跑静态页时，`api/presence` 会 404，页面自动使用演示数据；要看实时链路，把中继跑起来（`node relay/server.js`）并在前面加一个同源反代，或者直接打开线上地址。

调试参数：`?theme=dark|light` 临时切主题；`?debug=1` 在页面底部显示脚本错误。

## 目录

```text
食物新鲜度网页端/
├─ index.html
├─ manifest.webmanifest
├─ sw.js                      离线外壳（v2.6.7）
├─ server.mjs                 本地静态服务器
├─ start.cmd
├─ PROTOCOL.md                设备/中继/网页协议
├─ relay/                     中继源码（server.js、systemd unit）
├─ assets/
│  ├─ css/app.css
│  ├─ js/
│  │  ├─ app.js               路由与启动
│  │  ├─ store.js             状态、实时/演示切换、检测与记录
│  │  ├─ live.js              在线探测与 WebSocket 接入
│  │  ├─ sim.js               演示数据源
│  │  ├─ protocol.js          指标与判定文案
│  │  ├─ charts.js            曲线与羽流
│  │  ├─ particles.js         检测圆环的吸入粒子
│  │  ├─ ui.js                sheet / alert / toast / 分段控件 / 底栏
│  │  ├─ dom.js               DOM 与图标
│  │  └─ views/               device / monitor / detect / settings / diagnostics
│  └─ icons/
└─ docs/                      截图
```

## 已知限制

- 设备端还没实现 WSS 客户端；中继和 H5 已就绪，固件按 [PROTOCOL.md](PROTOCOL.md) 接上就会从演示切到实时。
- 查看端（`/host-h5/ws`）没有单独鉴权，同源页面即可连接；设备端用 token 鉴权。
- 中继只做转发与在线状态，不落库；采样记录仍只存在浏览器本机。
- 页面不提供 Wi-Fi 配网与蓝牙配对，这是有意为之。
