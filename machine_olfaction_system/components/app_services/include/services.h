/*
 * services.h -- 业务服务层
 *
 * BME690 已实采；SCD41/ADS1115/MQ-137 已预留自动探测。
 * 网络/音频/Modbus 的模拟状态仍按原接口保留。
 *
 * UI 只调用这里，不直接碰 Wi-Fi/BLE/音频/传感器/Modbus。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mq137.h"
#include "scd41.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HISTORY_MAX_RECORDS 20
#define SENSOR_TM_MAX_STEPS 10

typedef struct {
    uint16_t temp_c;  /* 该温阶目标温度 (°C) */
    uint16_t dur_ms;  /* 该温阶加热时长 (ms) */
    float rs_kohm;    /* 该温阶阻值 (kΩ)，无效为 NAN */
    bool ok;          /* gas_valid && heat_stable */
} sensor_tm_step_t;

typedef struct {
    uint32_t sequence;
    float temp_c;
    float humi_pct;
    float pressure_hpa;
    float rs_kohm;
    uint16_t co2_ppm;
    bool valid;
    bool gas_valid;
    bool co2_valid;
} history_record_t;

typedef struct {
    /* BME690 没有 TVOC/eCO2 寄存器；未接 BSEC 时这两个值恒为 NAN。 */
    float tvoc;    /* ppb, NAN = 不可用 */
    float eco2;    /* ppm, NAN = 不可用 */
    float temp;    /* °C, NAN = 不可用 */
    float humi;    /* % */
    float press;   /* hPa */
    float rs;      /* kΩ */

    bool present;         /* I²C 上找到 BME690 */
    bool valid;           /* 最近一次环境测量成功 */
    bool gas_valid;       /* 最近一次 Rs 有效 */
    bool heat_stable;     /* 加热已稳定；false 表示预热首帧 */
    uint8_t chip_id;      /* 0x61 */
    uint8_t variant_id;   /* BME690 = 0x02 */
    uint8_t heater_profile; /* heater_profile_id_t */
    uint8_t tm_step_count;  /* >1 表示多步温度调制，0/1 表示单点 */
    sensor_tm_step_t tm_steps[SENSOR_TM_MAX_STEPS];
    uint32_t sample_count;
    uint32_t age_ms;      /* 距最近一次成功采样 */
} sensor_data_t;

void services_init(void);
void services_update(void);

void sensor_get(sensor_data_t *out);
const char *sensor_status_text(void);

/** 加热调制策略查询与在线切换（立即持久化到 NVS，下一采样周期生效）。 */
uint8_t sensor_heater_profile(void);
bool sensor_set_heater_profile(uint8_t profile_id);
bool sensor_set_heater_profile_by_name(const char *name);
const char *sensor_heater_profile_name(uint8_t profile_id);
size_t services_format_heater_json(char *buf, size_t len);

typedef struct {
    scd41_data_t scd41;
    mq137_data_t mq137;
} aux_gas_data_t;

/** 预留辅助气体通道的线程安全快照；未接入时 present=false。 */
void aux_gas_get(aux_gas_data_t *out);
const char *aux_gas_status_text(void);

/** 统一格式化当前 BME690 + SCD41 传感快照为单行 JSON（供串口 OLF_JSON 与 BLE FFE1 共用）。 */
size_t services_format_sensor_json(char *buf, size_t len);

bool history_capture_current(void);
int history_count(void);
bool history_get(int newest_index, history_record_t *out);

bool net_wifi_enabled(void);
void net_wifi_set_enabled(bool en);
bool net_wifi_connected(void);
const char *net_wifi_status_text(void);
const char *net_wifi_ssid(void);
const char *net_ip(void);
uint8_t net_wifi_signal(void);

bool net_ble_enabled(void);
void net_ble_set_enabled(bool en);
bool net_ble_connected(void);
const char *net_ble_status_text(void);
const char *net_ble_name(void);

typedef enum {
    AUDIO_PROMPT_START_DETECTION = 0,
    AUDIO_PROMPT_DETECTION_DONE,
    AUDIO_PROMPT_DETECTION_CANCELLED,
    AUDIO_PROMPT_SENSOR_ERROR,
    AUDIO_PROMPT_SETTINGS_SAVED,
    AUDIO_PROMPT_FEATURE_ON,
    AUDIO_PROMPT_FEATURE_OFF,
    AUDIO_PROMPT_TEST,
    AUDIO_PROMPT_SAVE_ERROR,
    AUDIO_PROMPT_COUNT,
} audio_prompt_id_t;

bool audio_prompt_enabled(void);
void audio_set_prompt_enabled(bool en);
uint8_t audio_volume(void);
void audio_set_volume(uint8_t v);
bool audio_prompt_play(audio_prompt_id_t prompt);
void audio_play_test(void);

uint8_t modbus_addr(void);
void modbus_set_addr(uint8_t addr);
uint32_t modbus_baud(void);
void modbus_set_baud(uint32_t baud);
const char *modbus_status_text(void);

void services_device_id(char *buf, size_t len);

#ifdef __cplusplus
}
#endif
