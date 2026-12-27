#pragma once
#include "esp_err.h"

/* Initialize drv8837 first. After starting, the BLE motor task owns both
 * motors; do not call other motor APIs concurrently. Boot waits for commands.
 */
esp_err_t vorze_ble_start(void);

/* Called from task context after start. Host context decides whether to
 * advance the offline mode or disconnect the active BLE central.
 */
void vorze_ble_button_pressed(void);
