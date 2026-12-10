/*
 * esp_app_desc.h -- 仿真替身
 *
 * 固件从 esp_app_format 读取应用描述；PC 仿真只需要稳定的版本字符串。
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t magic_word;
    uint32_t secure_version;
    uint32_t reserv1[2];
    char version[32];
    char project_name[32];
    char time[16];
    char date[16];
    char idf_ver[32];
    uint8_t app_elf_sha256[32];
    uint32_t reserv2[20];
} esp_app_desc_t;

static inline const esp_app_desc_t *esp_app_get_description(void)
{
    static const esp_app_desc_t desc = { .version = "SIM-1.0.0" };
    return &desc;
}

#ifdef __cplusplus
}
#endif