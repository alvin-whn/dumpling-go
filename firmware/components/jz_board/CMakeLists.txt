idf_component_register(
    SRCS "jz_board.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_i2s freertos log
)
