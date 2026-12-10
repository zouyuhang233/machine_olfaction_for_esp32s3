# 基于多传感器融合与温度调制的典型食物新鲜度端侧判别系统 · BLE / 串口调试上位机

ESP32-S3 机器嗅觉项目的独立 Qt 6/C++ 调试上位机，支持 **BLE 蓝牙** 和 **USB 串口** 两种连接方式。连接后每秒接收并显示温湿度、气压和气体阻值日志。

界面标题使用缩写 **MSF-TM FFE**，对应 **M**ulti-**S**ensor **F**usion + **T**emperature **M**odulation + **F**ood **F**reshness **E**dge Evaluation。

![浅色界面](docs/ui-light.png)

![深色界面](docs/ui-dark.png)

![串口连接模式](docs/ui-serial-light.png)

## v1.3.0 更新（2026-12-09）

### 新增：界面随窗口等比缩放

- 以 **1320×820** 为设计基准，窗口拉大时**字号、控件高度、圆角、内边距一起放大**，不再出现"卡片变大了、字还是原来那么大"。
- 缩放比例按 `min(宽/1320, 高/820)` 计算，范围 **0.85×–2.0×**；窗口尺寸变化后 110 ms 防抖再生效，拖动窗口时不会抖。
- 中文标题、日志等宽字体、按钮高度、下拉框高度、分隔条粗细全部跟着缩放；清屏后重新打开也保持正确比例。

### 新增：左侧常驻图标栏（页签也搬到这里）+ 可折叠面板

- 窗口最左侧一条 **56 px 常驻栏**，从上到下：折叠 / 展开按钮 → 分隔线 → **调试页签** → 底部动作（扫描、连接 / 断开、清空日志）→ 明暗主题。
- 按钮三态：**未选 = 灰色线条图标 + 透明底**、**悬停 = 淡蓝高亮 + 淡蓝描边**、**选中 = 实心图标（主题蓝）+ 蓝色描边底**。
- 全部是**图标按钮，文字说明只在鼠标悬停时以 tooltip 出现**；图标取自阿里巴巴 Ant Design 图标集（iconfont 的下载接口需要登录，改用同源图标，SVG 放在 `assets/icons/`，随 exe 打包，不联网）。
- 图标有两套配色（浅色主题 `#667085` / 深色主题 `#98A2B3`），切换主题时自动换；「连接」按钮在已连接时变成「断开」图标与提示。
- 原来的顶部页签条已删除；页签**面板收起后依然留在常驻栏里**，位置不跳动。
- 面板本身仍是 298 px 的「设备连接」卡片，收起时整块滑进去、展开时滑出来。
- 分隔条上是 **‹|› 抓手**（悬停变主题蓝）：拖它调宽度、双击收起 / 展开；**收起后抓手仍留在栏边，可以直接拖回来**。
- **面板宽度固定为 224 px（设计基准，随界面整体缩放）**，分隔条只作视觉分隔，拖不动；收起仍是 320 ms 滑入动画。
- 除栏里的按钮外，还可以 **Ctrl+B** 收起 / 展开；把分隔条拖到很窄松手会自动吸附。
- 折叠状态写入配置，下次启动保持；启动时的恢复动作不回写配置。

### 折叠动画细节

- **320 ms 宽度动画**：宽度按 InOutCubic 从 298 收窄到 0；面板内容放在固定宽度的子控件里，**收窄全程整块被裁切着滑走**，按钮和文字不会被挤扁，也**不会缩到一半就淡没了**——只有最后 20% 才淡出并隐藏。
- 修复两处让动画"看不见"的问题：面板布局会把自身撑出最小宽度（`QSplitter` 卡在半路，只剩透明度在变）；以及面板 `minimumSizeHint` 被内部控件撑住。

### 新增：调试用的命令行开关

- `--size 1600x1000`：指定初始窗口尺寸。
- `--toggle-sidebar [毫秒]`：启动后延时触发展开 / 收起，便于截图验收动画。
- `--screenshot-delay <毫秒>`：配合 `--screenshot` 控制抓图时机。

## 功能

- BLE 扫描 / 连接 / 断开
- USB 串口刷新 / 连接 / 断开
- 自动优先识别 CH340、CP210x、ESP32 等 USB 串口
- 支持 115200、921600、460800、230400、9600 波特率
- 订阅 `FFE0 / FFE1` 通知
- 每秒解析一行 JSON
- 实时参数日志显示温度、湿度、气压、气体阻值和采样序号
- 原始 JSON / 人读日志切换
- 日志复制与清空
- 深色 / 浅色主题切换，设置保存在本机 `QSettings`
- 左侧连接面板可拖动调宽，最大 440 px，可拖到 0 隐藏，并自动保存宽度
- 高 DPI 渲染与高分屏自适应

## ESP32 数据协议

- 设备名：`Olfaction-ESP32`
- Service UUID：`FFE0`
- Characteristic UUID：`FFE1`
- 数据：Notify，UTF-8 JSON + `\n`

握手：

```json
{"type":"hello","device":"Olfaction-ESP32","fw":"...","interval_ms":1000}
```

传感器：

```json
{"type":"sensor","ms":12345,"temp_c":27.25,"humidity_pct":56.67,"pressure_hpa":1009.05,"gas_kohm":32.5,"valid":true,"gas_valid":true,"present":true,"chip_id":97,"variant_id":2,"sample":42}
```

串口模式使用 USB 串口 **115200 / 8N1**，固件每秒输出一行：

```text
I (12345) services: OLF_JSON {"type":"sensor","ms":12345,...}
```

上位机自动提取 `OLF_JSON` 后方的 JSON；同时兼容旧固件的 `BME690 #...` 文本日志。不可用字段为 JSON `null`，上位机显示 `--`。

## 构建环境

- Qt 6.11.1 MSVC 2022 64-bit
- Visual Studio 2022/2026 C++ 工具链
- CMake + Ninja
- Qt SerialPort 模块

BLE 必须使用 MSVC。Qt 的 MinGW Build 在 Windows 上没有完整的 WinRT BLE 支持。

```powershell
cmake -S . -B build-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_MAKE_PROGRAM=C:\Users\zyh\AppData\Local\Programs\Python\Python311\Scripts\ninja.exe `
  -DCMAKE_PREFIX_PATH=D:\Qt\6.11.1\msvc2022_64

cmake --build build-release --parallel
```

## 运行

### BLE 蓝牙模式

1. 打开 Windows 蓝牙。
2. ESP32 屏幕中开启蓝牙。
3. 启动 `OlfactionBleDebug.exe`，选择“BLE 蓝牙”。
4. 点击“扫描设备”，选择 `Olfaction-ESP32`。
5. 点击“连接设备”。

### USB 串口模式

1. 使用 USB 线连接 ESP32 和电脑。
2. 选择“串口”，点击“刷新”。
3. 选择 ESP32 对应的 COM 口，默认波特率 `115200`。
4. 点击“连接串口”。

检查界面样式时可以使用演示数据，不会发起真实连接：

```powershell
OlfactionBleDebug.exe --demo
OlfactionBleDebug.exe --demo --dark
OlfactionBleDebug.exe --serial-demo
```

自动连接指定串口进行调试：

```powershell
OlfactionBleDebug.exe --serial-connect COM12 --baud 115200
```

## 界面资源

为避免小尺寸位图图标在高分屏上发虚，主界面不使用装饰性小图标，改用留白、字号层级、状态色和简单几何强调。EXE、窗口和界面左上角统一使用用户提供的 `黑猫.png`，并生成包含 16–256 px 多尺寸的白色圆角图标，保证任务栏、桌面和高分屏下都清晰。

深色/浅色切换使用阿里巴巴 Iconfont 图标：太阳图标 5320519、月亮图标 9371346。顶部保留原生 Windows 标题栏，并跟随深浅主题切换，不使用自定义 iOS 风格窗口控件。

```text
C:\Users\zyh\Downloads\黑猫.png
```

## 单文件发布

生成可单独分发的 Windows x64 单文件 EXE：

```powershell
powershell -ExecutionPolicy Bypass -File .\packaging\build-standalone.ps1
```

默认输出到桌面：

```text
C:\Users\<用户名>\Desktop\MSF-TM_FFE_调试台_白底.exe
```

单文件内部已包含 Qt、插件、VC++ 运行库和全部应用资源。第一次运行时会按版本与内置数据哈希自动解压到：

```text
%LOCALAPPDATA%\OlfactionLab\OlfactionBleDebug\1.2.3-<数据哈希>
```

之后直接启动，不需要安装 Qt 或 Visual Studio。








