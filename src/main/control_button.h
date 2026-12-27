#pragma once
#include "esp_err.h"

/* Start after vorze_ble_start(). One event per debounced press, no ISR. */
esp_err_t control_button_start(void);
