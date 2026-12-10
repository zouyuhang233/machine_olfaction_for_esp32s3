/*
 * esp_timer.h -- PC 仿真垫片
 *
 * esp_timer_get_time() 返回"自仿真启动以来的微秒数"，
 * 用 QueryPerformanceCounter 实现，单调递增，等价于实机的 64 位 us 计时。
 */
#pragma once

#include <stdint.h>
#include <windows.h>

static inline int64_t esp_timer_get_time(void)
{
    static LARGE_INTEGER freq;
    static LARGE_INTEGER start;
    static int inited = 0;

    if (!inited) {
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&start);
        inited = 1;
    }

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (int64_t)((now.QuadPart - start.QuadPart) * 1000000LL / freq.QuadPart);
}