#pragma once

#include "drv8837.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WILDONE_GEAR_COUNT 10

/* Initialize drv8837 first. Gear is 0..9; gear 0 is running, not stopped.
 * reverse=false: forward; reverse=true: reverse.
 * Duty values are regression estimates rounded to integer percentages.
 * Caller must serialize calls, as with the underlying drv8837 APIs.
 */
esp_err_t wildone_set_gear(motor_id_t motor, int gear, bool reverse);

#ifdef __cplusplus
}
#endif
