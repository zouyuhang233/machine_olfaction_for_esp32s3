#pragma once

/*
 * cmd.h -- 异步命令通道（BLE FFE1 写入 + UART0 命令行共用）
 *
 * 所有下发命令都经无阻塞队列交给独立任务处理，绝不阻塞 BLE 协议栈回调。
 * 支持命令：
 *   {"cmd":"button","key":"left|right|ok|back"}  注入物理按键事件驱动屏幕
 *   {"cmd":"ping"}                               连通性自检
 *   {"cmd":"i2c_scan"}                           扫描共享 I²C0 总线
 *   {"cmd":"aux"}                                返回 SCD41 辅助气体快照
 *   {"cmd":"wifi_status"}                        返回当前 Wi-Fi 状态
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化命令队列与异步处理任务（services_init 调用）。 */
void cmd_init(void);

/** 启动 UART0 串口命令行接收任务（app_main 在 LVGL 启动后调用）。 */
void cmd_start_serial_rx(void);

/** 非阻塞投递一行 JSON 命令到命令队列（BLE 回调 / 串口接收均安全调用）。 */
bool cmd_submit_line(const char *line);

#ifdef __cplusplus
}
#endif
