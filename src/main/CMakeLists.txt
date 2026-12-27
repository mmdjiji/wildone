idf_component_register(SRCS "main.c" "drv8837.c" "wildone.c" "vorze_ble.c" "vorze_protocol.c"
                            "local_modes.c" "control_button.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_gpio esp_driver_ledc esp_rom esp_timer bt nvs_flash)
