/*
 * mq137.h -- MQ-137 氨类传感器 + ADS1115（预留，未实机验证）
 *
 * 硬件假设（可在 board_pins.h 调整）：
 *   MQ-137 AOUT -> 2:1 分压 -> ADS1115 A0
 *   ADS1115      -> I²C 0x48，共享 GPIO8/18
 *   MQ-137 加热丝 -> 5V + 外部 MOSFET，栅极 GPIO21
 *
 * MQ137_AUTO_HEAT_ON_PROBE 默认 1：探测到 ADS1115 后自动打开加热。
 * 如果还没接 MOSFET/加热丝，请在编译前改为 0，避免 GPIO21 输出高电平。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MQ137_AUTO_HEAT_ON_PROBE
#define MQ137_AUTO_HEAT_ON_PROBE 1
#endif

#ifndef MQ137_WARMUP_MS
#define MQ137_WARMUP_MS 180000U
#endif

typedef struct {
    bool ads1115_present;
    bool heater_on;
    bool valid;
    uint16_t adc_raw;
    float adc_voltage_v;
    float sensor_voltage_v;
    float rs_kohm;
    uint32_t warmup_remaining_ms;
    uint32_t sample_count;
    int64_t timestamp_us;
    esp_err_t last_error;
} mq137_data_t;

/** 探测 ADS1115 0x48 并检查配置寄存器。 */
esp_err_t mq137_probe(void);

/** 开关 MQ-137 加热丝（GPIO21 -> 外部 MOSFET）。 */
esp_err_t mq137_set_heater(bool on);

/** 轮询 ADS1115 A0；预热期间只更新剩余时间。 */
esp_err_t mq137_poll(void);

/** 线程安全地复制缓存。 */
void mq137_get(mq137_data_t *out);

bool mq137_ads1115_present(void);
const char *mq137_status_text(void);

#ifdef __cplusplus
}
#endif
