#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VORZE_SPEED_MAX 100U

typedef struct {
    bool stop;
    bool reverse;
    int gear;
} vorze_motor_command_t;

/* UFO-TW frame: [0x05, direction|speed_A, direction|speed_B].
 * Only identifier 0x05 is accepted.
 * Bit 7 is direction, bits 0..6 are speed (0..100).
 * Speed is a four-segment cycle: 0 -> forward maximum -> stop -> reverse
 * maximum -> stop, at 0/25/50/75/100 percent of the input range.
 * Bit 7 reverses the resulting direction globally; zero remains stopped.
 * Nonzero magnitude is quantized to the existing ten motor gears.
 * Decode both channels atomically; invalid frames do not change output.
 */
bool vorze_decode(const uint8_t *data, size_t len,
                  vorze_motor_command_t commands[2]);
