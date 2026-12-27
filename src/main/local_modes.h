#pragma once

#include <stdint.h>
#include "vorze_protocol.h"

typedef enum {
    LOCAL_MODE_STOP = 0,
    LOCAL_MODE_LOW,
    LOCAL_MODE_MEDIUM,
    LOCAL_MODE_HIGH,
    LOCAL_MODE_ALTERNATE,
    LOCAL_MODE_RAMP,
    LOCAL_MODE_COUNT,
} local_mode_t;

/* Pure pattern generation; no delays or hardware calls. Both motors receive
 * the same command. elapsed_ms is relative to entry into the selected mode.
 */
void local_mode_render(local_mode_t mode, uint32_t elapsed_ms,
                       vorze_motor_command_t commands[2]);
const char *local_mode_name(local_mode_t mode);
