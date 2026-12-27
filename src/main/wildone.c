#include "wildone.h"

/* duty_percent = (target_voltage + 6.1667) / 0.110
 * Based on measurements at 60%, 70%, 80%; higher duties are extrapolated.
 * drv8837_set_speed accepts integer percentages: round to nearest integer
 * and clamp to 100%. These are open-loop estimates, not regulated voltages.
 */
static const int s_gear_duty_percent[WILDONE_GEAR_COUNT] = {
    [0] = 64,   // Target 0.86 V; estimated duty 63.88%.
    [1] = 68,   // Target 1.31 V; estimated duty 67.97%.
    [2] = 71,   // Target 1.64 V; estimated duty 70.97%.
    [3] = 74,   // Target 1.92 V; estimated duty 73.52%.
    [4] = 77,   // Target 2.26 V; estimated duty 76.61%.
    [5] = 80,   // Target 2.60 V; estimated duty 79.70%.
    [6] = 83,   // Target 3.00 V; estimated duty 83.33%.
    [7] = 87,   // Target 3.40 V; estimated duty 86.97%.
    [8] = 95,   // Target 4.30 V; estimated duty 95.15%.
    [9] = 100,  // Target 5.00 V; estimated duty 101.52%, clamped (target not guaranteed).
};

esp_err_t wildone_set_gear(motor_id_t motor, int gear, bool reverse)
{
    if (gear < 0 || gear >= WILDONE_GEAR_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    const int duty = s_gear_duty_percent[gear];
    return drv8837_set_speed(motor, reverse ? -duty : duty);
}
