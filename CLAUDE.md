# CLAUDE.md — Claude Code 工作区指南

本仓库是 **基于 ESP32-S3 端侧智能的食物新鲜度检测系统**。每次在本仓库启动 Claude Code 时，请先遵守本文件及 [AGENTS.md](AGENTS.md) 中的强制规则。

## 1. 先读上下文（动手前必看）

1. [AGENTS.md](AGENTS.md) — **Windows PowerShell 强制规则与构建脚本**（必须遵守）
2. [docs/MEMORY.md](docs/MEMORY.md) — 长期决策、硬件现状、踩坑记录
3. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — 固件任务、并发与数据流

## 2. 当前协作分工与边界

- **你的主要职责**：代码审查（Code Review）、定位并修复指定 bug、独立工具脚本、按要求完成的局部重构。
- **不要越界**：
  - 未明确要求时，不要改动 `olfaction-ble-debug/`（目前由 DeepSeek 负责上位机页面），也不要擅自推倒重写主干架构。
  - 不要擅自恢复或删除 `git stash`（例如 `stash@{0}`）。
  - 不要修改中文文案而不核查 `ui_font_prompt_cn_*` 字库覆盖。
- **语言**：统一使用**简体中文**沟通与汇报。

## 3. 当前硬件与传感器范围

- **当前启用**：
  - **BME690**（I²C0 `0x76`，SDA=`GPIO8`，SCL=`GPIO18`）：温湿度、气压、300℃ forced 气体阻值 `Rs`（kΩ）。
  - **SCD41 / SCD40**（共享 I²C0 `0x62`）：NDIR CO₂（ppm）、温度、湿度；每 5 秒出数。
- **当前暂停**：
  - **MQ-137 暂不启用**（`services.c` 中 `APP_ENABLE_MQ137=0`），保持 `GPIO21` 低电平，不要重新打开自动加热或 ADS1115 探测。
- **核心原则**：未接传感器或数据无效时必须输出 `null` / `--`，**严禁伪造**传感器数值、新鲜度结论或联网成功状态。

## 4. 固件 ↔ 上位机统一传感器 JSON 协议

串口（`OLF_JSON {...}`，115200 8N1）与 BLE GATT（Service `0xFFE0` / Char `0xFFE1`，设备名 `Olfaction-ESP32`）共用 `services_format_sensor_json()`，1 Hz 推送单行 JSON：

```json
{
  "type": "sensor",
  "ms": 12345,
  "temp_c": 25.30,
  "humidity_pct": 52.10,
  "pressure_hpa": 1013.20,
  "gas_kohm": 48.50,
  "valid": true,
  "gas_valid": true,
  "heat_stable": true,
  "present": true,
  "chip_id": 97,
  "variant_id": 2,
  "sample": 42,
  "co2_ppm": 612,
  "scd41_temp_c": 25.40,
  "scd41_humi_pct": 51.80,
  "scd41_present": true,
  "scd41_valid": true
}
```

- `heat_stable=false` 表示 BME690 仍处于加热预热首帧，曲线应忽略该帧的 `gas_kohm`。
- SCD41 未接或未完成首次 5 秒测量时，`co2_ppm` / `scd41_temp_c` / `scd41_humi_pct` 为 `null`，`scd41_valid` 为 `false`。

## 5. 构建与验收命令（Windows PowerShell）

```powershell
# 固件编译
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action build

# 烧录 / 串口监视（按实际 COM 口调整）
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action flash -Port COM12
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action monitor -Port COM12

# 空白字符与 diff 检查
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\check-diff.ps1
```

## 6. 目录速览

- `machine_olfaction_system/` — ESP-IDF v5.1.2 固件工程（唯一引脚源：`components/bsp/include/board_pins.h`）
- `olfaction-ble-debug/` — Qt6 BLE/串口调试上位机
- `sim/` — Windows 免硬件 LVGL UI 仿真器
- `docs/` — 项目总览、架构、硬件接线与排障文档
- `tools/` — PowerShell 封装脚本
