/*
 * board_pins.h -- 这块板子的引脚事实（唯一来源）
 *
 * 换线只改这个文件。当前接法（1.54" ST7789 240x240，8 脚模块）：
 *
 *   屏 GND -> GND        屏 VCC -> 3V3
 *   屏 SCL -> GPIO12     屏 SDA -> GPIO11
 *   屏 RST -> GPIO14     屏 DC  -> GPIO9
 *   屏 CS  -> GPIO10     屏 BLK -> GPIO13
 *   BLK 为高电平点亮、低电平关闭，驱动层已按高有效 PWM 处理。
 *
 * 5V 四线风扇（YD-5v-4线风扇-30cm）：
 *   黑 GND、红 5V、黄 TACH 不接、蓝 PWM -> GPIO17（25 kHz）。
 *
 * 新屏没有板载按键，使用 4 个外接按键：
 *   LEFT / RIGHT / OK / BACK
 *   GPIO38 保持空闲；
 *   GPIO21 预留为 MQ-137 加热丝 MOSFET 栅极（默认低电平）。
 */
#pragma once

#include "driver/gpio.h"
#include "driver/spi_master.h"

/* ---------------- 1.54" ST7789 240x240 ---------------- */
#define BOARD_LCD_SPI_HOST  SPI2_HOST
#define BOARD_LCD_SCLK      GPIO_NUM_12
#define BOARD_LCD_MOSI      GPIO_NUM_11
#define BOARD_LCD_CS        GPIO_NUM_10
#define BOARD_LCD_DC        GPIO_NUM_9
#define BOARD_LCD_RST       GPIO_NUM_14
#define BOARD_LCD_BL        GPIO_NUM_13

#define BOARD_LCD_WIDTH     240
#define BOARD_LCD_HEIGHT    240

/* ST7789 支持高速 SPI；40 MHz 兼顾动画刷新和飞线稳定性。
 * 若杜邦线较长出现花屏，依次降到 30 / 20 / 15 MHz。 */
#define BOARD_LCD_SPI_HZ    40000000

/* ---------------- 5V 四线 PWM 风扇 ---------------- */
#define BOARD_FAN_PWM       GPIO_NUM_17
#define BOARD_FAN_PWM_HZ    25000

/* ---------------- 共享 I²C0（BME690 / SCD41 / ADS1115） ----------------
 * BME690 扩展板：
 *   H1-1 GND、H1-3 SDI→GPIO8、H1-4 SCK→GPIO18；
 *   H2-1 VDD/H2-3 VDDIO→3.3V、H2-2 GND；
 *   H3 短接 CSB—VDDIO、H4 短接 SDO—GND，地址 0x76。
 *
 * 预留设备：
 *   SCD40/SCD41 0x62（3.3V，同一组 SDA/SCL）；
 *   ADS1115     0x48（ADDR 接 GND，采集 MQ-137 A0）。
 * 多个模块都有 I²C 上拉时，只保留一组 4.7k。
 */
#define BOARD_I2C_PORT 0
#define BOARD_I2C_SDA  GPIO_NUM_8
#define BOARD_I2C_SCL  GPIO_NUM_18
#define BOARD_I2C_HZ   100000

#define BOARD_BME690_I2C_ADDR 0x76
#define BOARD_SCD4X_I2C_ADDR  0x62
#define BOARD_ADS1115_I2C_ADDR 0x48

/* 兼容旧代码命名 */
#define BOARD_BME690_I2C_PORT BOARD_I2C_PORT
#define BOARD_BME690_I2C_SDA  BOARD_I2C_SDA
#define BOARD_BME690_I2C_SCL  BOARD_I2C_SCL
#define BOARD_BME690_I2C_HZ   BOARD_I2C_HZ

/* ---------------- 预留 MQ-137（ADS1115 A0 + 外部 MOSFET） ----------------
 * MQ-137 AOUT 先用约 3:1 分压（建议 1M / 500k）再进 ADS1115 A0；
 * 这样 0–5V 输出会缩到 0–1.67V，落在 ±2.048V PGA 内。
 * 加热丝用 5V 供电，由 GPIO21 控制外部 N-MOSFET，不能直接接 ESP32。
 */
#define BOARD_MQ137_HEATER_GPIO          GPIO_NUM_21
#define BOARD_MQ137_HEATER_ACTIVE_LEVEL  1
#define BOARD_MQ137_ADS_CHANNEL          0
#define BOARD_MQ137_CIRCUIT_VOLTAGE_V    5.0f
#define BOARD_MQ137_LOAD_RESISTOR_KOHM   10.0f
#define BOARD_MQ137_ADC_DIVIDER_RATIO    3.0f

/* ---------------- 4 键（按下拉低到 GND） ---------------- */
#define BOARD_KEY_LEFT      GPIO_NUM_6
#define BOARD_KEY_RIGHT     GPIO_NUM_7
#define BOARD_KEY_OK        GPIO_NUM_4
#define BOARD_KEY_BACK      GPIO_NUM_5
