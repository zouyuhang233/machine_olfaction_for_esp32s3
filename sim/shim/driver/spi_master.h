/*
 * driver/spi_master.h -- PC 仿真垫片
 *
 * bsp.h 的接口里出现 spi_device_handle_t / SPI2_HOST。
 * 仿真没有 SPI 总线，给个空壳类型即可。
 */
#pragma once

typedef struct spi_device_t *spi_device_handle_t;

typedef enum {
    SPI1_HOST = 0,
    SPI2_HOST = 1,
    SPI3_HOST = 2,
} spi_host_device_t;