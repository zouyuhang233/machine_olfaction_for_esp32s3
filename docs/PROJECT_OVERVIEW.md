# 基于 ESP32-S3 端侧智能的食物新鲜度检测系统设计与实现

> 当前版本：2026-12-10 | ESP32-S3 N16R8 | ST7789 240×240 | BME690 + MQ-137 + SCD41（三路气体） | 4 键交互 | SU-03T 提示音 | PWM 风扇

本项目是一套运行在 ESP32-S3 上的机器嗅觉终端，面向**冰箱存储（保鲜层，约 4±1 ℃）与常温存储（约 25 ℃）**中的**肉类、水果、蔬菜三类食物**，通过 **BME690（温度调制 VOC/VSC）+ MQ-137（氨/胺类）+ SCD41（CO₂）三路气体传感**采集温度、湿度、气压与气体响应，在 240×240 屏幕上显示实时数据、菜单设置、历史记录和气体阻值曲线，并通过 SU-03T / LU-03T 语音模块播放中文提示音；最终输出食物类别、新鲜度三档与可食用建议。当前固件已实机接入 BME690，SCD41 与 MQ-137 驱动已预留、尚未实机验证。

当前重点是 **稳定、可操作的整机固件与硬件联调**。食物新鲜度推理、真实 Wi-Fi/BLE 连接和 Modbus RTU 从站仍属于后续接口，界面不会伪造识别结果或连接成功状态。

---

## 一、当前完成度

| 模块 | 状态 | 说明 |
|---|---|---|
| ESP32-S3 固件 | 已完成 | ESP-IDF 5.1.2，预留辅助气体接口后编译产物 1,205,072 B；本轮未重新烧录 |
| ST7789 屏幕 | 已完成 | 240×240、原生窗口 offset=(0,0)、0° 方向 |
| LVGL UI | 已完成 | 原生 240×240、昼夜主题、全中文字体、星系吸收动效 |
| 4 键交互 | 已完成 | 左/右/确认/返回，GPIO6/7/4/5，按下拉低 |
| BME690 | 已完成 | I2C 0x76，每秒一次温度、湿度、气压和 Rs 采样 |
| 辅助气体接口 | 代码已预留 | SCD41 0x62、ADS1115 0x48、MQ-137 A0、加热 GPIO21；未实机验证 |
| 实时曲线 | 已完成 | X 轴时间、Y 轴气体阻值 kΩ，自动量程 |
| 历史记录 | 已完成 | NVS 持久化，最多 20 条 |
| SU-03T 提示音 | 固件已完成 | UART1 发送 1–9 号中文播报消息；模块端需烧录匹配行为 |
| BLE 调试通道 | 已完成 | 真实 GATT 服务 FFE0/FFE1，设备名 Olfaction-ESP32，每秒通知 JSON |
| Qt BLE / 串口调试上位机 | 已完成 | `olfaction-ble-debug`，BLE 与 USB 串口双模式、实时参数日志、深浅主题、单文件发布 |
| PWM 风扇 | 页面与固件已完成 | 5V 四线风扇，GPIO17/25kHz；自动与手动控制、NVS 保存 |
| UI 仿真器 | 已完成 | `sim/`：LVGL 9.4 Windows GDI 后端、2.5× 缩放，直接编译 `components/ui`，A/D/W/S 四键映射，免硬件预览 |
| 中文字库 | 基本完成 | `ui_font_prompt_cn_12/14/16/20` + `ui_font_fan_cn_14/16/20`，覆盖率 165/166 非 ASCII 字符；**缺全角 `？`（U+FF1F）**，出现在"恢复默认？"弹窗标题 |
| 食物新鲜度推理 | 待接入 | 结果页显示“待接入/待检测”，不生成假结论 |
| 真实 Wi-Fi/BLE | 部分完成 | BLE 调试数据通道已完成；Wi-Fi 配网与 BLE 业务连接仍待接入 |
| Modbus RTU 从站 | 待接入 | 当前保留参数和状态文本 |

## 二、硬件组成

| 部件 | 型号/规格 | 关键说明 |
|---|---|---|
| 主控 | ESP32-S3 N16R8 | 16 MB Flash、8 MB PSRAM，当前串口 COM12 @ 115200 |
| 屏幕 | ST7789 1.54 寸 240×240 | 8 Pin SPI，RGB565，SPI2 DMA，40 MHz |
| 气体/环境传感器 | BME690 | I2C 0x76，SDA GPIO8，SCL GPIO18 |
| 辅助气体（预留） | SCD41 + ADS1115 + MQ-137 | 共享 I2C；ADS1115 A0；MQ-137 加热 GPIO21 |
| 按键 | 4 个独立轻触键 | 左/右/确认/返回；内部上拉，按下拉低 |
| 语音模块 | SU-03T / LU-03T | 串口控制、自带功放；模块 VCC 5V |
| 喇叭 | 4Ω 或 8Ω | 只接模块 SPK+ / SPK-，不能接 ESP32 GPIO |
| 风扇 | YD 5V 30×30×10mm 四线 PWM | PWM 接 GPIO17，TACH 暂不接 |

### 2.1 完整引脚表

| 功能 | ESP32-S3 引脚 | 对方引脚 | 说明 |
|---|---|---|---|
| 屏幕 SCLK | GPIO12 | SCL/SCLK | SPI2 时钟 |
| 屏幕 MOSI | GPIO11 | SDA/MOSI | SPI2 数据 |
| 屏幕 CS | GPIO10 | CS | 片选 |
| 屏幕 DC | GPIO9 | DC | 数据/命令 |
| 屏幕 RST | GPIO14 | RST | 复位 |
| 屏幕 BL | GPIO13 | BLK | LEDC PWM 背光，高电平点亮 |
| 共享 I2C SDA | GPIO8 | SDI/SDA | BME690 / SCD41 / ADS1115 共用，4.7k 上拉 |
| 共享 I2C SCL | GPIO18 | SCK/SCL | BME690 / SCD41 / ADS1115 共用，4.7k 上拉 |
| 左键 | GPIO6 | 按键一端 | 另一端 GND，按下为低 |
| 右键 | GPIO7 | 按键一端 | 另一端 GND，按下为低 |
| 确认键 | GPIO4 | 按键一端 | 另一端 GND，按下为低 |
| 返回键 | GPIO5 | 按键一端 | 另一端 GND，按下为低 |
| SU-03T RX | GPIO15 / UART1_TX | B6 / UART1_RXD | ESP32 发消息给语音模块 |
| SU-03T TX | GPIO16 / UART1_RX | B7 / UART1_TXD | 语音模块回传消息给 ESP32 |
| 风扇 PWM | GPIO17 | 蓝线 PWM | 25kHz，0–100% 转速 |
| MQ-137 加热 | GPIO21 | MOSFET 栅极 | 预留，默认低；不能直接接加热丝 |
| 共地 | GND | 模块 GND | ESP32、屏幕、BME690、语音模块必须共地 |

### 2.2 电源与安全

- 屏幕只接 3.3V，不要接 5V。
- BME690 使用项目扩展板 v1.0；H3 短接 `CSB—VDDIO` 选择 I²C，H4 短接 `SDO—GND` 设置地址 0x76，VDD/VDDIO 均接 3.3V。
- SU-03T 模块 VCC 接 5V，电流至少 550 mA，建议 5V/1A；模块 3V3 是输出，不能当输入。
- 喇叭只接模块 18 SPK+、17 SPK-；SPK± 是差分输出，不能把任意一端接 GND。
- GPIO17 已用于风扇 PWM；GPIO18 已用于共享 I2C SCL，不能再接语音 UART。
- GPIO21 已预留为 MQ-137 加热 MOSFET 栅极；GPIO38 保持空闲。

## 三、快速开始

### 3.1 构建

```bat
cd /d C:\Users\zyh\Desktop\machine_olfaction_for_esp32s3\machine_olfaction_system
set IDF_TOOLS_PATH=C:\Espressif
set IDF_PATH=C:\Espressif\frameworks\esp-idf-v5.1.2
call C:\Espressif\frameworks\esp-idf-v5.1.2\export.bat
C:\Espressif\python_env\idf5.1_py3.11_env\Scripts\python.exe C:\Espressif\frameworks\esp-idf-v5.1.2\tools\idf.py build
```

### 3.2 烧录与监视

```bat
C:\Espressif\python_env\idf5.1_py3.11_env\Scripts\python.exe C:\Espressif\frameworks\esp-idf-v5.1.2\tools\idf.py -p COM12 flash
C:\Espressif\python_env\idf5.1_py3.11_env\Scripts\python.exe C:\Espressif\frameworks\esp-idf-v5.1.2\tools\idf.py -p COM12 monitor
```

退出监视按 `Ctrl+]`。详细步骤见 [docs/QUICKSTART.md](QUICKSTART.md)。

## 四、4 键操作总览

| 按键 | GPIO | 通用作用 |
|---|---|---|
| 左 | GPIO6 | 焦点左移 / 数值减小 / 曲线页返回 |
| 右 | GPIO7 | 焦点右移 / 数值增加 / 首页进入实时监测 |
| 确认 | GPIO4 | 进入 / 开始检测 / 保存 / 切换开关 |
| 返回 | GPIO5 | 退出编辑 / 返回上一级 / 首页进入菜单 |

- 首页：确认开始检测；右键进入实时监测；返回键进入菜单。
- 菜单包含 8 张卡片：传感器、网络、蓝牙、声音、显示、风扇、系统、历史，系统与历史位于最后两格。
- 设置页左右选择或调节，确认保存，返回取消。
- 风扇页可切换自动/手动；自动模式待机 30%、检测 100%、结果页 35%，手动模式可调 0–100%。
- 历史记录左右翻页，确认或返回关闭。

完整页面矩阵见 [docs/UI_OPERATION.md](UI_OPERATION.md)。

## 五、SU-03T 中文提示音

ESP32 使用 UART1、9600 8N1 发送官方串口输入帧：

```text
AA 55 消息号 55 AA
```

| 消息号 | 触发时机 | 建议播报 |
|---:|---|---|
| 1 | 开始检测 | 开始检测 |
| 2 | 检测完成并保存成功 | 检测完成 |
| 3 | 检测取消 | 检测已取消 |
| 4 | 传感器数据无效 | 传感器连接异常，请检查 |
| 5 | 设置保存成功 | 设置已保存 |
| 6 | 功能开启 | 功能已开启 |
| 7 | 功能关闭 | 功能已关闭 |
| 8 | 测试播放 | 提示音正常 |
| 9 | 历史保存失败 | 保存失败，请重试 |

> 重要：只接好喇叭还不够。出厂固件没有本项目的 1–9 号串口输入行为，必须在智能公元平台生成并烧录匹配固件。详细步骤见 [提示音串口协议](../器件文档/SU-03T语音模块/提示音串口协议.md)。

## 六、仓库结构

```text
machine_olfaction_for_esp32s3/
├─ machine_olfaction_system/      ESP-IDF 固件工程
│  ├─ components/app_services/   NVS、BME690 服务、辅助气体缓存、历史记录、SU-03T UART、BLE GATT
│  ├─ components/ui/             AiDoGUI 页面、4 键交互、星系动效、中文字库
│  ├─ components/bme690/         BME690 I2C 与 Bosch 驱动封装
│  ├─ components/scd41/          SCD40/41 CO₂ 驱动（未上机）
│  ├─ components/mq137/          ADS1115 + MQ-137 驱动（未上机）
│  ├─ components/i2c_bus/        共享 I²C0 总线 + 互斥锁
│  ├─ components/lcd/            ST7789 驱动
│  ├─ components/buttons/        4 键扫描与消抖
│  └─ main/app_main.c            初始化顺序与主入口
├─ lvgl_ui/                      可编辑的 LVGL 设计工程（AiDoGUI Designer 源）
├─ sim/                          LVGL 9.4 Windows 仿真器：直接编 components/ui，免硬件预览 UI
├─ olfaction-ble-debug/          Qt6/C++ BLE 调试上位机
├─ olfaction-host/               Qt6/C++ Modbus 主站上位机（服务海信 HX_Fridge 模组）
├─ 器件文档/                     屏幕、BME690、SU-03T、风扇和接线资料
├─ 硬件制作/                     BME690 扩展板、评审与上电检查
├─ 选题/                         开题报告、BOM 与选型说明
├─ docs/                         项目总览、项目记忆、快速上手、UI、架构、测试与排障
│  ├─ PROJECT_OVERVIEW.md        项目总览
│  └─ MEMORY.md                  项目决策、历史记录和长期上下文
└─ 临时调试文件/                 1.2 GB 临时目录（已 gitignore，可随时清理）
```

> `sim/`、`olfaction-ble-debug/` 是独立工程，**源码入库、构建产物（`build*/`、`dist/`、`*.zip`、`*.exe`）不进仓库**；`olfaction-host/`（海信 Modbus 主站）已于 2026-12-09 之后移出工作区。详见 [项目记忆](MEMORY.md) 第 13 节。

## 七、文档导航

| 文档 | 内容 |
|---|---|
| [docs/README.md](README.md) | 全量文档索引与阅读顺序 |
| [docs/QUICKSTART.md](QUICKSTART.md) | 环境、构建、烧录、串口监视和上电检查 |
| [docs/HARDWARE.md](HARDWARE.md) | 接线、电源、上电检查和验收表 |
| [docs/UI_OPERATION.md](UI_OPERATION.md) | 4 键页面矩阵、编辑流程和提示音节点 |
| [docs/ARCHITECTURE.md](ARCHITECTURE.md) | 启动顺序、组件职责、任务并发和数据流 |
| [docs/TESTING_AND_TROUBLESHOOTING.md](TESTING_AND_TROUBLESHOOTING.md) | 实机验证记录、自检清单和故障排查 |
| [BLE / 串口调试上位机](../olfaction-ble-debug/README.md) | Qt6/C++ BLE 与 USB 串口连接、实时参数和日志 |
| [machine_olfaction_system/README.md](../machine_olfaction_system/README.md) | 固件详细实现、引脚、显示和 Modbus 预留表 |
| [docs/MEMORY.md](MEMORY.md) | 项目决策、历史、踩坑和待办 |
| [器件文档/README.md](../器件文档/README.md) | 器件资料索引 |
| [器件文档/语音模块与喇叭/README.md](../器件文档/语音模块与喇叭/README.md) | 喇叭、5V 供电、UART 实物接线 |
| [器件文档/SU-03T语音模块/提示音串口协议.md](../器件文档/SU-03T语音模块/提示音串口协议.md) | 1–9 号消息和模块端配置 |
| [硬件制作/README.md](../硬件制作/README.md) | 扩展底板与 BME690 扩展板总览 |
| [选题/README.md](../选题/README.md) | 开题报告、BOM 和选型差异 |

## 八、已验证与未完成边界

### 已验证

- ST7789 240×240 正常点亮，旋转、偏移和背光控制正确。
- BME690 实机识别，Chip_Id=0x61、Variant_Id=0x02，温湿度和气压正常。
- 4 键导航、长按连发、焦点保持、编辑确认/取消、息屏唤醒正常。
- 菜单 8 卡片、历史记录 NVS、实时曲线和自动量程正常。
- SU-03T UART1 初始化成功，提示音消息队列和 9 类事件发送路径已接入。
- 2026-12-07 BME690 扩展板 v1.0 实机接入，`Chip_Id=0x61 / Variant_Id=0x02`；连续运行 120 次采样无 panic/WDT。
- 2026-12-07 固件构建、COM12 烧录和启动日志验证通过；实测约 27.3°C、62.3%RH、1008.85hPa、Rs≈49.5kΩ。
- 2026-12-08 ESP32 BLE GATT 服务实机广播 `Olfaction-ESP32`，Qt6 BLE 上位机完成编译、深浅色界面和部署包。

### 未完成

- 食物新鲜度模型与训练数据、推理输出。
- 真实 Wi-Fi 配网/连接；BLE 业务配对与可靠传输优化。
- Modbus RTU 从站寄存器读写。
- SU-03T 模块端 1–9 号串口输入行为的实际烧录与逐条试听。
- 风扇实机风流、噪声和最低启动占空比验收。
- TVOC/eCO2 的 BSEC 或自定义气味指数。

## 九、开发约定

1. UI 不直接操作 UART、I2C、Wi-Fi 或 BLE，统一通过 `components/app_services`。
2. 耗时操作不能放在 LVGL 线程；提示音使用单元素队列和独立发送任务。
3. 不在界面伪造传感器数据、推理结果、Wi-Fi/BLE 连接成功或 Modbus 状态。
4. 修改用户可见中文后，必须同步检查 `ui_font_prompt_cn_12/14/16/20` 字库字符覆盖。
5. 文档、引脚表和接线说明必须与当前代码一起更新。

## 十、说明

本仓库包含课程/竞赛项目的硬件资料、固件和文档。第三方数据手册、厂商工具和固件归各自权利人所有；仓库内引用仅用于学习、调试与设备集成。


