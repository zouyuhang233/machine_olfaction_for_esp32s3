# machine_olfaction_system —— ESP32-S3 机器嗅觉固件

基于 **ESP-IDF v5.1.2** 的电子鼻固件工程。目标板：**ESP32-S3-WROOM-1 N16R8**（16 MB Flash + 8 MB Octal PSRAM），调试串口 **COM12 @115200**。

> 全项目背景、选型、采购、硬件评审和调试计划见 `..\docs\MEMORY.md`；快速上手、4 键操作、架构和排障见 `..\docs\README.md`。

## 当前状态

| 项 | 状态 |
|---|---|
| 编译 | 通过（2026-12-08，预留辅助气体接口后 `machine_olfaction_system.bin` 1,205,072 B；本轮未重新烧录） |
| 显示屏 | ✅ **1.54 寸 ST7789，240×240，RGB565，SPI 40 MHz，默认 0°** |
| UI | ✅ `lvgl_ui` 新导出的 **原生 240×240** 界面：首页 / 检测 / 结果 / 菜单 / 传感器 / 网络 / 蓝牙 / 声音 / 显示 / 系统 / 风扇（昼夜主题）；首页、检测、结果带星系吸收动效；顶部 Wi-Fi/蓝牙图标随开关与连接状态变化；所有动态提示、状态文字和确认框均为中文 |
| 按键 | ✅ **4 键**：左 / 右 / 确认 / 返回，消抖 + 左右连发；GPIO38 空闲，GPIO21 预留给 MQ-137 加热 |
| 稳定性 | ✅ 启动约 1.5 s；17 页自动巡页无崩溃、无看门狗复位；LVGL 栈 24 KB，页面按需创建 |
| 风扇 | ✅ 5V 四线 PWM，GPIO17/25kHz；自动/手动控制、NVS 保存 |
| BME690 | ✅ 项目扩展板 v1.0（H3 CSB—VDDIO、H4 SDO—GND，地址 0x76）；I²C 实机识别 Chip_Id=0x61 / Variant_Id=0x02 并周期采样温湿度、气压、Rs |
| 辅助气体接口 | 代码已预留：SCD41 0x62、ADS1115 0x48、MQ-137 A0、加热 MOSFET GPIO21；未接时自动探测并告警，不产生假数据 |
| 业务代码 | BLE GATT 调试通道已完成；Wi-Fi 与 Modbus RTU 待接入；SU-03T 提示音通过 UART1 接入 |

## 目录

```text
main/app_main.c          初始化顺序：设置 → BSP → LCD → LVGL → 服务 → UI
components/bsp/          引脚、SPI2 DMA、复位、LEDC 背光
components/lcd/          ST7789 240×240 驱动、旋转/偏移、RGB565、XRGB8888 抖动
components/buttons/      4 键轮询、12 ms 消抖、左右键按住连发
components/lvgl_port/    LVGL 9.4 移植、1 ms tick、40 行绘制缓冲、24 KB 任务栈
components/app_services/ NVS 设置、BME690 服务、辅助气体缓存、SU-03T 提示音串口
components/i2c_bus/      共享 I²C0 总线 + 互斥锁
components/bme690/       BME690 驱动
components/scd41/        SCD40/SCD41 CO₂ 预留驱动
components/mq137/        ADS1115 + MQ-137 预留驱动
components/ui/           AiDoGUI 240×240 导出代码 + app_ui.c 四键交互 + galaxy_effect.c
partitions.csv           NVS 24K / phy_init 4K / factory 4M / storage ~11.7M / coredump 512K
sdkconfig.defaults       配置权威；sdkconfig 是生成物
build/                   构建产物（gitignore）
```

## 四键操作

所有按键一端接 GPIO、另一端接 GND；GPIO 内部上拉，按下为低。GPIO38 保持空闲；GPIO21 预留为 MQ-137 加热 MOSFET 栅极，默认低电平。

| 按键 | GPIO | 作用 |
|---|---|---|
| 左 | GPIO6 | 焦点左移 / 数值减小 |
| 右 | GPIO7 | 焦点右移 / 数值增大 |
| 确认 | GPIO4 | 确认 / 开始检测 / 进入编辑 |
| 返回 | GPIO5 | 返回 / 取消 / 退出编辑 |

页面逻辑：

- **首页**：确认开始检测；返回进入菜单。首页底部左右两个快捷图标已删除，只保留中央星系动效。
- **检测页**：3.2 s 自动出结果；确认跳过，返回取消。
- **结果页**：确认进入菜单，返回回首页。
- **菜单页**：左右循环选择 8 张卡片（传感器 / 网络 / 蓝牙 / 声音 / 显示 / 风扇 / 系统 / 历史），确认进入，返回回首页。
- **传感器页**：只读展示；返回回菜单。
- **网络 / 蓝牙页**：确认切换开关，返回回菜单。
- **声音页**：左右选行；确认进入音量编辑，编辑中左右调节、确认保存、返回取消；提示音和测试播放用确认键执行。
- **风扇页**：左右选模式或转速；模式行确认切换自动/手动；转速行确认进入调速，左右每次 5%，确认保存、返回取消。自动模式待机 30%、检测 100%、结果页 35%，息屏停止。
- **显示页**：左右选行；确认切换昼夜主题、旋转方向、进入亮度编辑或息屏；亮度编辑中左右调节、确认保存、返回取消。
- **系统页**：左右选行；确认切换波特率、重启或恢复默认；返回回菜单。
- 页面切换有 180 ms 输入锁；焦点按页面记忆；音量/亮度编辑只有确认才写 NVS，返回会恢复原值。

## 实时数据

- **传感器 / 检测页**：温度、湿度、气压、气阻、响应值每 500 ms 从 BME690 服务刷新。
- **网络页**：Wi-Fi 状态、SSID、信号强度、IP、开关状态同步刷新。
- **蓝牙页**：广播/连接状态、设备名称同步刷新。
- **声音 / 显示 / 风扇页**：音量、提示音、亮度、旋转角、风扇模式与转速实时同步。
- **系统页**：设备 ID 使用真实 MAC 后 6 位生成，固件版本读取当前应用描述，波特率来自设置。
- **识别结果页**：推理尚未接入，不再伪造“牛肉 / 新鲜 / 92%”，统一显示 `待接入 / 待检测 / --`。

## 顶部无线状态图标

- **关闭**：对应 Wi-Fi / 蓝牙图标隐藏，只保留电池图标。
- **开启但未连接**：图标显示为琥珀色，右下角为琥珀色状态点。
- **连接成功**：图标变为绿色，右下角出现绿色勾选徽标，并带 220 ms 淡入动画。
- 所有页面每 500 ms 同步一次状态；切换昼夜主题时自动使用对应的高对比配色。
- Wi-Fi 仍为模拟服务。BLE 已接入真实 NimBLE GATT：设备名 `Olfaction-ESP32`，服务 `FFE0`、特征 `FFE1`，每秒通知一行 JSON；`net_ble_connected()` 返回真实连接状态。
- USB 调试串口 **115200 / 8N1** 每秒输出一行 `OLF_JSON {...}`，Qt 上位机可直接解析，也可与 ESP-IDF 普通日志同时使用。

## 风扇（PWM 控制）

- **风扇**：YD 5V 30×30×10 mm 四线 PWM。
- **接线**：红 +5V、黑 GND、蓝 PWM→GPIO17；黄 TACH 当前不接。
- **PWM**：LEDC 25 kHz，0–100%。
- **自动逻辑**：待机 30%、检测 100%、结果页 35%、息屏 0%。
- **手动逻辑**：风扇页设置 0–100%，写入 NVS；待机、检测、结果页都使用手动值。
- **电源**：风扇与 SU-03T 同时工作时建议 5V/2A，所有 GND 共地。
- 详细接线：`..\器件文档\YD-5v-4线风扇-30cm\README.md`。

## 辅助气体传感器预留（未实装）

> **状态：代码已预留并编译通过；SCD41、ADS1115、MQ-137 均未实机接入验证。**

| 设备 | 预留接线 | 地址/引脚 |
|---|---|---|
| SCD40 / SCD41 | 3.3V、GND、SDA=GPIO8、SCL=GPIO18 | I²C 0x62 |
| ADS1115 | 3.3V、GND、SDA=GPIO8、SCL=GPIO18，ADDR=GND | I²C 0x48 |
| MQ-137 加热 | 5V 加热丝 + 外部 N-MOSFET，栅极 GPIO21 | AO3400 等逻辑电平管 |
| MQ-137 输出 | AOUT → 3:1 分压 → ADS1115 A0 | 代码默认 RL=10k、分压比 3:1 |

- **不要**把 MQ-137 加热丝直接接 GPIO21 或 3.3V；必须用 5V 和外部 MOSFET。
- ADS1115 探测成功后默认自动打开 MQ-137 加热；还没接 MOSFET 时把 `components/mq137/include/mq137.h` 里的 `MQ137_AUTO_HEAT_ON_PROBE` 改为 0。
- MQ-137 预热 180 秒后才标记有效；Rs 是相对特征，不能当作已标定氨气 ppm。
- 未接入时串口只会打印 `SCD41 未接入`、`ADS1115 未接入`，不会伪造数据。
- 当前数据通过 `aux_gas_get()` 和串口日志读取，尚未加入 240×240 UI、BLE JSON 或 Modbus。
- 详细接线与验收见 `..\docs\AUX_SENSORS.md`。

## 语音模块与喇叭（提示音已接入）

- **方案**：LU-03T / SU-03T 离线语音模块，自带喇叭功放；不使用 MAX98357A/I²S。
- **喇叭**：接模块 `SPK+`（18）/ `SPK-`（17），实物白色 2Pin 座即喇叭输出；4Ω/8Ω 均可。
- **禁止**：不要把喇叭接到 ESP32 GPIO、3.3V 或 5V；SPK+/SPK- 是差分输出，不能把任意一端接 GND。
- **模块供电**：`VCC` 接 **5V**（至少 550mA，建议 5V/1A），`GND` 与 ESP32 共地；`3V3` 是模块输出，不要当输入。
- **UART 已接入**：ESP32 `GPIO15(TX) → B6(RXD)`、`GPIO16(RX) ← B7(TXD)`，3.3V 逻辑直连，9600 8N1。
- **不要用 GPIO17/18 接语音**：当前共享 I²C 已占用 GPIO18 作为 SCL；GPIO17 已用于风扇 PWM，不能与当前 I²C/风扇同时复用。
- **当前状态**：ESP32 固件已按官方 `AA 55 消息号 55 AA` 帧发送 1 到 9 号提示音消息；UI 只入队，独立任务发送，不阻塞 LVGL。模块喇叭接线正确后，还需给模块烧录匹配的串口输入行为。
- 详细说明：`..\器件文档\语音模块与喇叭\README.md`。

## 显示实现要点

1. **新屏参数**：ST7789，240×240，RGB565（`COLMOD=0x55`），SPI 40 MHz。
2. **有效区偏移**：本批 `YW-T114-V1.0` 是**原生 240×240 窗口，所有方向 `offset=(0,0)`**。加 80 行偏移会把 UI 整体下移，造成顶部噪声和底部裁切。
3. **背光 BLK**：高电平点亮、低电平关闭；LEDC PWM 已按高有效实现。
4. **默认方向**：0°，`MADCTL=0x00`。NVS 里旧屏遗留的 3 会在本次升级时自动迁移为 0。
5. **SPI 必须 DMA**：单行 RGB565 为 480 B，`max_transfer_sz = 240 × 2`。
6. **启动性能**：AiDoGUI 导出代码默认会一次性建 17 屏，已在 `ui.c` 改成只建首页、其余页面按需创建，避免启动约 8 s 导致任务看门狗。
7. **LVGL 栈**：24 KB；绘制缓冲 240×40×4 B；UI 任务优先级 5。
8. **字体/对比度**：Toast、确认框和网络/蓝牙动态状态使用专用中文点阵字体（14/16/20 px，4 bpp）；浅色主题正文、弱文本、强调色均已加深，深色主题辅助文字提高亮度。

## 星系吸收动效

- **实现**：`components/ui/galaxy_effect.c`，46 个真实 LVGL 粒子，不用 240×240 的大 Canvas。
- **3D 视觉**：椭圆吸积盘、两层旋转轨道弧、粒子径向缩放/亮度衰减、近层切向拉伸和闪烁。
- **页面节奏**：
  - 首页：慢速吸收，适合待机；
  - 检测页：明显加速、提高亮度、吸积盘转快；
  - 结果页：降速缓落，形成“分析完成”的稳定感；
  - 菜单和设置页：关闭粒子层，避免干扰文字与焦点。
- **优化**：33 ms 定时器、固定对象池、粒子到核心后回收复用；任务栈和 LVGL 内存不随页面切换持续增长。
- **同步**：进入页面时自动挂到对应 Stage 的最底层，现有圆环、文字、焦点环和按钮保持在粒子之上。
## 构建 / 烧录（Windows）

```bat
cmd /c "set PROCESSOR_ARCHITECTURE=AMD64&& set IDF_TOOLS_PATH=C:\Espressif&& set IDF_PATH=C:\Espressif\frameworks\esp-idf-v5.1.2&& call C:\Espressif\frameworks\esp-idf-v5.1.2\export.bat >nul && C:\Espressif\python_env\idf5.1_py3.11_env\Scripts\python.exe C:\Espressif\frameworks\esp-idf-v5.1.2\tools\idf.py build"
```

```bat
cmd /c "set PROCESSOR_ARCHITECTURE=AMD64&& set IDF_TOOLS_PATH=C:\Espressif&& set IDF_PATH=C:\Espressif\frameworks\esp-idf-v5.1.2&& call C:\Espressif\frameworks\esp-idf-v5.1.2\export.bat >nul && C:\Espressif\python_env\idf5.1_py3.11_env\Scripts\python.exe C:\Espressif\frameworks\esp-idf-v5.1.2\tools\idf.py -p COM12 flash"
```

## 工程约定

- `sdkconfig.defaults` 是配置权威；改配置后重新 `set-target` 或删除 `sdkconfig`。
- `CONFIG_ESPTOOLPY_FLASHMODE_QIO=y`，但实际烧写可用 DIO，启动后启用 QIO，不是错误。
- `FREERTOS_HZ=1000`：为 Modbus RTU 的 3.5 字符静默时间保留毫秒级精度。
- 新增或修改界面中文提示后，必须重新提取字符并用 `lv_font_conv` 生成 14/16/20 px 三套提示字体，否则新增汉字会显示方框。
- 绑定 `lvgl_ui` 时不要把 `.ai-workspace/session.json` 推到 GitHub，已加入根 `.gitignore`。

## 与上位机联调契约

串口 **115200 / 8N1**，从站 ID **1**，轮询 500 ms，超时 800 ms。Modbus 4x 保持寄存器：

| 地址 | 内容 | 类型 |
|---|---|---|
| 40001 | TVOC (ppb) | u16 |
| 40002 | eCO2 (ppm) | u16 |
| 40003–40004 | 温度 | float ABCD |
| 40005–40006 | 湿度 | float ABCD |
| 40007 | 电池电压（mV，上位机 ×0.001） | u16 |

⚠️ **TVOC/eCO2 不是 BME690 寄存器直读值**，需运行 BSEC 或改为自定义气味指数；尚未接入时不得把原始 Rs 冒充 TVOC/eCO2。
- 提示音消息号、模块端配置和逐条测试：`..\器件文档\SU-03T语音模块\提示音串口协议.md`。

