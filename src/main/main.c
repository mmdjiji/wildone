#include "wildone.h"
#include "vorze_ble.h"
#include "control_button.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "wildone";

/* Call after motor initialization and before BLE starts.
 * This demo runs forever, leaving motor B asleep.
 */
void motor_demo(void)
{
    ESP_LOGW(TAG, "Motor A gear demo starts in 3 seconds");
    vTaskDelay(pdMS_TO_TICKS(3000));
    int gear = 0;
    while (1) {
        ESP_ERROR_CHECK(wildone_set_gear(MOTOR_A, gear, false));
        ESP_LOGI(TAG, "Motor A forward: gear %d; hold 3 seconds", gear);
        vTaskDelay(pdMS_TO_TICKS(3000));
        gear = (gear + 1) % WILDONE_GEAR_COUNT;
    }
}

void app_main(void)
{
    const drv8837_pins_t pins[MOTOR_COUNT] = {
        [MOTOR_A] = {CONFIG_MOTOR_A_IN1, CONFIG_MOTOR_A_IN2, CONFIG_MOTOR_A_SLEEP},
        [MOTOR_B] = {CONFIG_MOTOR_B_IN1, CONFIG_MOTOR_B_IN2, CONFIG_MOTOR_B_SLEEP},
    };
    ESP_ERROR_CHECK(drv8837_init(pins));
    ESP_LOGI(TAG, "PWM=%d Hz; B asleep", CONFIG_MOTOR_PWM_HZ);
    ESP_LOGI(TAG, "A wiring: INA1=GPIO%d INA2=GPIO%d SleepA=GPIO%d",
             CONFIG_MOTOR_A_IN1, CONFIG_MOTOR_A_IN2, CONFIG_MOTOR_A_SLEEP);

    // motor_demo();

    ESP_LOGI(TAG, "Starting XToys UFO-TW BLE control");
    ESP_ERROR_CHECK(vorze_ble_start());
    ESP_ERROR_CHECK(control_button_start());
}
