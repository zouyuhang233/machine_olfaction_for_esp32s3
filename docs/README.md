# 项目文档索引

本目录集中放跨模块文档；器件原厂资料、硬件评审和开题材料仍保留在各自目录。

## 推荐阅读顺序

| 顺序 | 文档 | 适合谁 |
|---:|---|---|
| 1 | [项目总览](PROJECT_OVERVIEW.md) | 第一次接触项目的人 |
| 2 | [快速上手](QUICKSTART.md) | 要编译、烧录、接线的人 |
| 3 | [硬件接线与电源](HARDWARE.md) | 接线、上电检查和电源分配 |
| 4 | [SCD41 / MQ-137 预留接口](AUX_SENSORS.md) | 后续接 CO₂ 和氨类传感器 |
| 5 | [4 键与 UI 操作](UI_OPERATION.md) | 整机测试和演示人员 |
| 6 | [软件架构](ARCHITECTURE.md) | 继续改固件的人 |
| 7 | [测试与排障](TESTING_AND_TROUBLESHOOTING.md) | 复现问题、验收和排障人员 |
| 8 | [项目记忆](MEMORY.md) | 需要历史决策和踩坑记录的人 |

## 当前状态速览（2026-12-09）

| 项 | 现状 |
|---|---|
| 固件 | 构建、烧录通过；`machine_olfaction_system.bin` **1,205,072 B**，app 分区占用 28.7% |
| 已完成 | ST7789 240×240 + LVGL 9.4 原生界面（17 个静态页 + 风扇页/实时曲线/历史浮层）、4 键交互、BME690 实机每秒采集、历史记录、PWM 风扇、SU-03T 提示音 UART、BLE GATT 调试通道、Qt BLE/串口调试上位机 |
| 未开始 | 端侧推理（模型/数据）、Modbus RTU 从站、真实 Wi-Fi 配网、BSEC（TVOC/eCO2）、**BME690 多步加热剖面** |
| 代码就绪但未上机 | SCD41（0x62）、ADS1115 + MQ-137（0x48 + A0），数据尚未进 UI |
| 版本管理 | **2026-12-10 已整体提交并推送到 GitHub**（146 个文件 / 10.4 MB）：`docs/` 重组、辅助气体组件、`sim/` 与 `olfaction-ble-debug/` 源码一同入库；构建产物与临时目录按 `.gitignore` 排除 |

> 细节与历史决策见 [项目记忆](MEMORY.md)；"已验证 / 未完成"的边界见 [项目总览](PROJECT_OVERVIEW.md) 第八节。

## 外部网站

- [智能公元平台](https://www.smartpi.cn/)
- [机芯智能帮助文档](http://help.aimachip.com/)
- [SU-03T 官方资料页](https://docs.aimachip.com/zh-cn/latest/file/offlineVoice/SU03T.html)

## 按主题查找

### 固件与构建

- [固件工程说明](../machine_olfaction_system/README.md)
- [快速上手：环境、构建、烧录、监视](QUICKSTART.md)
- [硬件接线与电源](HARDWARE.md)
- [软件架构与并发模型](ARCHITECTURE.md)

### 交互与显示

- [4 键页面矩阵与提示音节点](UI_OPERATION.md)
- [LVGL 设计工程说明](../lvgl_ui/README.md)
- [ST7789 屏幕资料](../器件文档/1.54寸TFT彩屏_ST7789_240x240/README.md)

### 工具与仿真

| 目录 | 是什么 | 怎么用 |
|---|---|---|
| [sim/](../sim/) | LVGL 9.4 的 Windows 仿真器，**直接编译固件的 `components/ui`**，免硬件预览 UI 与 4 键交互 | `cmake -S sim -B sim/build -G Ninja && cmake --build sim/build`，然后跑 `sim/build/olfaction_sim.exe`（A/D=左右，W=确认，S=返回）；需先 `idf.py build` 拉一次 LVGL |
| [olfaction-ble-debug/](../olfaction-ble-debug/README.md) | Qt6 BLE/串口调试台，连本项目 `Olfaction-ESP32`（FFE0/FFE1，1 Hz JSON） | 见该目录 README；`dist/` 是可直接运行的绿色目录 |
| [olfaction-host/](../olfaction-host/README.md) | Qt6 Modbus RTU 主站上位机（服务海信 HX_Fridge 模组，约 14.8k 行） | 见该目录 README；与本项目固件只共用 BLE UUID，**协议层不互通** |

> 这三个目录目前都是**独立工程、尚未纳入 git**（`sim/` 更被 `docs/TESTING_AND_TROUBLESHOOTING.md` 4.10 列为"不要提交"），入库规则待定，见 [项目记忆](MEMORY.md) 第 13 节。

### 硬件与器件

- [器件资料总索引](../器件文档/README.md)
- [硬件制作总览](../硬件制作/README.md)
- [BME690 扩展板](../硬件制作/BME690扩展板/README.md)
- [BLE / 串口调试上位机](../olfaction-ble-debug/README.md)
- [BME690 使用与调试指南](../器件文档/BME690/BME690_使用与调试指南.md)
- [SCD41 / MQ-137 预留接口](AUX_SENSORS.md)

### 语音与喇叭

- [语音模块与喇叭接线](../器件文档/语音模块与喇叭/README.md)
- [SU-03T 提示音串口协议](../器件文档/SU-03T语音模块/提示音串口协议.md)
- [SU-03T 平台配置与烧录图文教程](../器件文档/SU-03T语音模块/平台配置图文教程.md)
- [SU-03T 官方资料清单](../器件文档/SU-03T语音模块/资料清单.md)

### 选题与采购

- [开题报告和 BOM 索引](../选题/README.md)
- [长期项目记忆](MEMORY.md)

## 文档维护规则

1. 引脚、任务、消息号、构建大小变化时，必须同步更新对应文档。
2. 用户可见中文变化时，检查字库是否包含新增字符。
3. 没有实机验证的功能要明确写“待接入”或“未验证”，不能写成已完成。
4. 临时目录、构建产物、独立上位机仓库和日志不进入主仓库。
