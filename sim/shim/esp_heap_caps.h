/*
 * esp_heap_caps.h -- PC 仿真垫片
 *
 * 固件只在日志里打印剩余堆，用来观察有没有泄漏。
 * PC 上没有内部 SRAM / PSRAM 之分，这里返回固定标称值，
 * 只为让日志格式成立，不代表真实内存。
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define MALLOC_CAP_INTERNAL  (1 << 0)
#define MALLOC_CAP_SPIRAM    (1 << 1)
#define MALLOC_CAP_8BIT      (1 << 2)
#define MALLOC_CAP_DMA       (1 << 3)
#define MALLOC_CAP_DEFAULT   (1 << 4)

static inline size_t heap_caps_get_free_size(uint32_t caps)
{
    return (caps & MALLOC_CAP_SPIRAM) ? (size_t)8u * 1024u * 1024u
                                      : (size_t)200u * 1024u;
}

static inline void *heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    return malloc(size);
}

static inline void heap_caps_free(void *p)
{
    free(p);
}