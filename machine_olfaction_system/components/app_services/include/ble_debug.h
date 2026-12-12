#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_DEBUG_DEVICE_NAME "Olfaction-ESP32"

void ble_debug_init(void);
void ble_debug_set_enabled(bool enabled);
bool ble_debug_is_connected(void);
const char *ble_debug_device_name(void);
void ble_debug_send_line(const char *line);

#ifdef __cplusplus
}
#endif
