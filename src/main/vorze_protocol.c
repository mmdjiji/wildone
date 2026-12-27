#include "vorze_protocol.h"
#include "wildone.h"

bool vorze_decode(const uint8_t *data, size_t len,
                  vorze_motor_command_t commands[2])
{
    if (data == NULL || commands == NULL || len != 3 || data[0] != 0x05) {
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        if ((data[i + 1] & 0x7f) > VORZE_SPEED_MAX) {
            return false;
        }
    }
    for (int i = 0; i < 2; ++i) {
        const unsigned speed = data[i + 1] & 0x7f;
        /* Signed triangular wave over one full input range:
         * 0 -> +max -> 0 -> -max -> 0.
         */
        const int phase = (int)(4 * speed);
        const int maximum = VORZE_SPEED_MAX;
        int strength;
        if (phase <= maximum) {
            strength = phase;
        } else if (phase <= 3 * maximum) {
            strength = 2 * maximum - phase;
        } else {
            strength = phase - 4 * maximum;
        }
        const unsigned magnitude = strength < 0 ? (unsigned)(-strength) : (unsigned)strength;
        const bool global_reverse = (data[i + 1] & 0x80) != 0;
        commands[i] = (vorze_motor_command_t){
            .stop = magnitude == 0,
            .reverse = (strength < 0) != global_reverse,
            .gear = magnitude == 0 ? 0 : (int)((magnitude - 1) * WILDONE_GEAR_COUNT / VORZE_SPEED_MAX),
        };
    }
    return true;
}
