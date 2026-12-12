# 基于 ESP32-S3 端侧智能的食物新鲜度检测系统设计与实现

> ESP32-S3 N16R8 · BME690 + MQ-137 + SCD41 · 温度调制 · 冰箱保鲜层肉类/水果/蔬菜三分类与新鲜度/可食用性判断 · 4 键交互 · SU-03T 中文提示音

项目完整说明、硬件接线、UI 操作、测试记录和长期项目记忆已统一归档到 `docs` 目录。

## 文档入口

- [文档总索引](docs/README.md)
- [项目总览](docs/PROJECT_OVERVIEW.md)
- [快速上手](docs/QUICKSTART.md)
- [硬件接线与电源](docs/HARDWARE.md)
- [4 键与 UI 操作](docs/UI_OPERATION.md)
- [软件架构](docs/ARCHITECTURE.md)
- [测试与排障](docs/TESTING_AND_TROUBLESHOOTING.md)
- [传感器接入与排障](docs/SENSOR_BRINGUP.md)
- [项目记忆与历史决策](docs/MEMORY.md)

## 工具

- [食物新鲜度 Web 控制台](食物新鲜度网页端/README.md)（H5：实时数据、曲线、检测记录与在线状态）
- [BLE / 串口调试上位机](olfaction-ble-debug/README.md)
- [Modbus 主站上位机（海信模组）](olfaction-host/README.md)
- [LVGL 设计工程](lvgl_ui/README.md)
- [UI 仿真器](sim/)（免硬件预览界面）
- [统一 ESP-IDF 构建/烧录脚本](tools/idf.ps1)

