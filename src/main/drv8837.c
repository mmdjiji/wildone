#include "drv8837.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define PWM_MODE LEDC_LOW_SPEED_MODE
#define PWM_TIMER LEDC_TIMER_0
#define PWM_FULL_SCALE 1024U

typedef struct {
    drv8837_pins_t pins;
    bool awake;
    int direction;
} motor_state_t;
static const char *TAG = "drv8837";
static motor_state_t s_motors[MOTOR_COUNT];
static bool s_initialized;

static ledc_channel_t channel(motor_id_t motor, int input)
{
    return (ledc_channel_t)(motor * 2 + input);
}

static bool valid_motor(motor_id_t motor)
{
    return motor == MOTOR_A || motor == MOTOR_B;
}

static bool valid_pin(int pin)
{
    /* Exclude flash, strapping, USB and UART console pins. */
    return pin == 0 || pin == 1 || (pin >= 3 && pin <= 7) || pin == 10;
}

static esp_err_t inputs_low(motor_id_t motor)
{
    /* Force idle immediately, without waiting for the next PWM period. */
    esp_err_t first = ledc_stop(PWM_MODE, channel(motor, 0), 0);
    esp_err_t second = ledc_stop(PWM_MODE, channel(motor, 1), 0);
    s_motors[motor].direction = 0;
    return first != ESP_OK ? first : second;
}

static esp_err_t wake(motor_id_t motor)
{
    motor_state_t *state = &s_motors[motor];
    if (!state->awake) {
        ESP_RETURN_ON_ERROR(gpio_set_level(state->pins.sleep, 1), TAG, "Wake failed");
        /* Datasheet twake = 30 us; use 1 ms margin. */
        esp_rom_delay_us(1000);
        state->awake = true;
    }
    return ESP_OK;
}

static esp_err_t fail_safe(motor_id_t motor, esp_err_t result)
{
    if (result != ESP_OK) {
        gpio_set_level(s_motors[motor].pins.sleep, 0);
        s_motors[motor].awake = false;
        inputs_low(motor);
    }
    return result;
}

esp_err_t drv8837_init(const drv8837_pins_t pins[MOTOR_COUNT])
{
    ESP_RETURN_ON_FALSE(!s_initialized, ESP_ERR_INVALID_STATE, TAG, "Already initialized");
    ESP_RETURN_ON_FALSE(pins != NULL, ESP_ERR_INVALID_ARG, TAG, "Missing pins");
    uint64_t used = 0;
    for (int i = 0; i < MOTOR_COUNT; ++i) {
        const int list[] = {pins[i].in1, pins[i].in2, pins[i].sleep};
        for (int j = 0; j < 3; ++j) {
            ESP_RETURN_ON_FALSE(valid_pin(list[j]), ESP_ERR_INVALID_ARG, TAG, "Reserved/invalid GPIO");
            uint64_t bit = 1ULL << list[j];
            ESP_RETURN_ON_FALSE(!(used & bit), ESP_ERR_INVALID_ARG, TAG, "Duplicate GPIO");
            used |= bit;
        }
    }
    /* Hold both bridges asleep before attaching PWM. */
    for (int i = 0; i < MOTOR_COUNT; ++i) {
        s_motors[i] = (motor_state_t){.pins = pins[i]};
        ESP_RETURN_ON_ERROR(gpio_reset_pin(pins[i].sleep), TAG, "Sleep reset failed");
        ESP_RETURN_ON_ERROR(gpio_set_level(pins[i].sleep, 0), TAG, "Sleep latch failed");
        ESP_RETURN_ON_ERROR(gpio_set_direction(pins[i].sleep, GPIO_MODE_OUTPUT), TAG, "Sleep GPIO failed");
    }
    const ledc_timer_config_t timer = {
        .speed_mode = PWM_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = PWM_TIMER,
        .freq_hz = CONFIG_MOTOR_PWM_HZ,
        .clk_cfg = LEDC_USE_XTAL_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "PWM timer failed");
    for (int i = 0; i < MOTOR_COUNT; ++i) {
        for (int input = 0; input < 2; ++input) {
            const ledc_channel_config_t cfg = {
                .gpio_num = input == 0 ? pins[i].in1 : pins[i].in2,
                .speed_mode = PWM_MODE,
                .channel = channel((motor_id_t)i, input),
                .timer_sel = PWM_TIMER,
                .duty = 0,
                .hpoint = 0,
            };
            ESP_RETURN_ON_ERROR(ledc_channel_config(&cfg), TAG, "PWM channel failed");
        }
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t drv8837_coast(motor_id_t motor)
{
    if (!valid_motor(motor)) { return ESP_ERR_INVALID_ARG; }
    if (!s_initialized) { return ESP_ERR_INVALID_STATE; }
    return fail_safe(motor, inputs_low(motor));
}

esp_err_t drv8837_set_speed(motor_id_t motor, int percent)
{
    if (!valid_motor(motor) || percent < -100 || percent > 100) { return ESP_ERR_INVALID_ARG; }
    if (!s_initialized) { return ESP_ERR_INVALID_STATE; }
    if (percent == 0) { return drv8837_coast(motor); }
    const int direction = percent > 0 ? 1 : -1;
    motor_state_t *state = &s_motors[motor];
    if (state->direction != direction) {
        esp_err_t err = inputs_low(motor);
        if (err != ESP_OK) { return fail_safe(motor, err); }
        /* Also separates brake -> drive; not a mechanical stopping guarantee. */
        vTaskDelay(pdMS_TO_TICKS(CONFIG_MOTOR_REVERSE_COAST_MS) + 1);
    }
    esp_err_t err = wake(motor);
    if (err != ESP_OK) { return fail_safe(motor, err); }
    const unsigned magnitude = percent > 0 ? (unsigned)percent : (unsigned)(-percent);
    const uint32_t duty = (magnitude * PWM_FULL_SCALE + 50U) / 100U;
    /* 1024 is legal at 10-bit on C3, below its maximum timer resolution.
     * It represents constant HIGH, making +/-100 full duty. */
    const ledc_channel_t active = channel(motor, direction > 0 ? 0 : 1);
    err = ledc_set_duty(PWM_MODE, active, duty);
    if (err == ESP_OK) { err = ledc_update_duty(PWM_MODE, active); }
    if (err != ESP_OK) { return fail_safe(motor, err); }
    state->direction = direction;
    return ESP_OK;
}

esp_err_t drv8837_brake(motor_id_t motor)
{
    if (!valid_motor(motor)) { return ESP_ERR_INVALID_ARG; }
    if (!s_initialized) { return ESP_ERR_INVALID_STATE; }
    esp_err_t err = inputs_low(motor);
    if (err != ESP_OK) { return fail_safe(motor, err); }
    err = wake(motor);
    if (err != ESP_OK) { return fail_safe(motor, err); }
    /* DRV8837 IN1=IN2=1 shorts the motor terminals low. */
    err = ledc_stop(PWM_MODE, channel(motor, 0), 1);
    if (err == ESP_OK) { err = ledc_stop(PWM_MODE, channel(motor, 1), 1); }
    return fail_safe(motor, err);
}

esp_err_t drv8837_set_sleep(motor_id_t motor, bool sleep)
{
    if (!valid_motor(motor)) { return ESP_ERR_INVALID_ARG; }
    if (!s_initialized) { return ESP_ERR_INVALID_STATE; }
    esp_err_t err = gpio_set_level(s_motors[motor].pins.sleep, 0);
    s_motors[motor].awake = false;
    if (err == ESP_OK) { err = inputs_low(motor); }
    if (err == ESP_OK && !sleep) { err = wake(motor); }
    return fail_safe(motor, err);
}
