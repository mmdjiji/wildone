#pragma once

#include <stdbool.h>
#include "driver/gpio.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MOTOR_A = 0, MOTOR_B, MOTOR_COUNT } motor_id_t;
typedef struct {
    gpio_num_t in1;
    gpio_num_t in2;
    gpio_num_t sleep;
} drv8837_pins_t;

/* Owns LEDC low-speed timer 0 and channels 0..3. Call once from task context.
 * Caller must serialize all APIs; they are not ISR-safe.
 * Initialization leaves both drivers asleep, with inputs low.
 * Allowed C3FH4 GPIOs: 0,1,3,4,5,6,7,10. All six must be distinct.
 */
esp_err_t drv8837_init(const drv8837_pins_t pins[MOTOR_COUNT]);
/* Signed PWM percentage -100..100: positive IN1 PWM, negative IN2 PWM.
 * Zero coasts; nonzero automatically wakes. This controls duty, not RPM.
 * Direction changes insert a coast interval, not a guaranteed mechanical stop.
 */
esp_err_t drv8837_set_speed(motor_id_t motor, int percent);
esp_err_t drv8837_coast(motor_id_t motor);
esp_err_t drv8837_brake(motor_id_t motor);
/* Both sleep and wake clear speed. Wake leaves the motor coasting. */
esp_err_t drv8837_set_sleep(motor_id_t motor, bool sleep);

#ifdef __cplusplus
}
#endif
