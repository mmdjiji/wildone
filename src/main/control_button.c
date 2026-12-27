#include "control_button.h"
#include "vorze_ble.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static bool s_started;

static void button_task(void *arg)
{
    const int active = CONFIG_CONTROL_BUTTON_ACTIVE_LEVEL;
    int candidate = gpio_get_level(CONFIG_CONTROL_BUTTON_GPIO);
    int stable = candidate;
    unsigned samples = 0;
    /* A button held during startup must first be released. */
    bool armed = stable != active;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
        int level = gpio_get_level(CONFIG_CONTROL_BUTTON_GPIO);
        if (level != candidate) {
            candidate = level;
            samples = 0;
        } else if (samples < 3) {
            ++samples;
            if (samples == 3 && stable != candidate) {
                stable = candidate;
                if (stable != active) {
                    armed = true;
                } else if (armed) {
                    armed = false;
                    vorze_ble_button_pressed();
                }
            }
        }
    }
}

esp_err_t control_button_start(void)
{
    if (s_started) { return ESP_ERR_INVALID_STATE; }
    const int pin = CONFIG_CONTROL_BUTTON_GPIO;
    const int motor_pins[] = {CONFIG_MOTOR_A_IN1, CONFIG_MOTOR_A_IN2, CONFIG_MOTOR_A_SLEEP,
                             CONFIG_MOTOR_B_IN1, CONFIG_MOTOR_B_IN2, CONFIG_MOTOR_B_SLEEP};
    if (!GPIO_IS_VALID_GPIO(pin)) { return ESP_ERR_INVALID_ARG; }
    for (unsigned i = 0; i < sizeof(motor_pins) / sizeof(motor_pins[0]); ++i) {
        if (pin == motor_pins[i]) { return ESP_ERR_INVALID_ARG; }
    }
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = CONFIG_CONTROL_BUTTON_ACTIVE_LEVEL == 0 ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = CONFIG_CONTROL_BUTTON_ACTIVE_LEVEL == 1 ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&config);
    if (err != ESP_OK) { return err; }
    if (xTaskCreate(button_task, "control_button", 2048, NULL, 4, NULL) != pdPASS) {
        gpio_reset_pin(pin);
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    ESP_LOGI("control_button", "GPIO%d active=%d; local modes / BLE disconnect", pin,
             CONFIG_CONTROL_BUTTON_ACTIVE_LEVEL);
    return ESP_OK;
}
