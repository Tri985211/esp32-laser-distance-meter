idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_driver_i2c esp_lcd nvs_flash vl53l0x
)
