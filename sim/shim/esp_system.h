/*
 * esp_system.h -- PC 仿真垫片
 *
 * 实机 esp_restart() 是芯片复位；仿真里没有"复位"可言，
 * 这里打印一行后正常退出进程（退出码 0），行为可预期。
 */
#pragma once

#include <stdio.h>
#include <stdlib.h>

static inline void esp_restart(void)
{
    fprintf(stdout, "[SIM] esp_restart() -> 仿真进程退出（实机会复位芯片）\n");
    fflush(stdout);
    exit(0);
}