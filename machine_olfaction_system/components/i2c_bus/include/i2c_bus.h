/*
 * i2c_bus.h -- 全机共享 I²C0 总线
 *
 * 总线设备：
 *   BME690   0x76
 *   SCD41    0x62（预留）
 *   ADS1115  0x48（预留，MQ-137 模拟采集）
 *
 * 所有事务都必须经过本组件，避免 BME690 与辅助传感器并发访问时互相打断。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 安装共享 I²C 驱动；可重复调用。 */
esp_err_t i2c_bus_init(void);

/** 总线是否已经安装。 */
bool i2c_bus_ready(void);

/** 标准 I²C 写事务（START + addr/W + data + STOP）。 */
esp_err_t i2c_bus_write(uint8_t addr, const uint8_t *data, size_t len, TickType_t timeout);

/** 标准 I²C 读事务（START + addr/R + data + STOP）。 */
esp_err_t i2c_bus_read(uint8_t addr, uint8_t *data, size_t len, TickType_t timeout);

/** 写寄存器后立即读（Repeated START）。 */
esp_err_t i2c_bus_write_read(uint8_t addr,
                             const uint8_t *write_data, size_t write_len,
                             uint8_t *read_data, size_t read_len,
                             TickType_t timeout);

/** 写 8 位寄存器地址 + 若干数据字节。 */
esp_err_t i2c_bus_write_reg(uint8_t addr, uint8_t reg,
                            const uint8_t *data, size_t len,
                            TickType_t timeout);

/** 写 8 位寄存器地址并读取若干字节。 */
esp_err_t i2c_bus_read_reg(uint8_t addr, uint8_t reg,
                           uint8_t *data, size_t len,
                           TickType_t timeout);

/** 扫描 I²C 总线 0x08–0x77，返回应答的 7 位地址列表。 */
esp_err_t i2c_bus_scan(uint8_t *addrs, size_t max, size_t *count);

#ifdef __cplusplus
}
#endif
