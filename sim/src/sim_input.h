/*
 * sim_input.h -- 仿真专用：把 LVGL 窗口句柄交给按键层
 *
 * 只有仿真工程用，固件里不存在这个文件。
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/** 传入 LVGL 显示窗口的 HWND；按键只在该窗口位于前台时生效。 */
void sim_buttons_attach_window(void *hwnd);

#ifdef __cplusplus
}
#endif