idf_component_register(
    SRCS "esp_keypad.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_timer freertos
)
