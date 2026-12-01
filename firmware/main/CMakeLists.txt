idf_component_register(
    SRCS "main.c" "jz_adpcm.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES jz_board jz_ble jz_ui nvs_flash heap esp_app_format esp_system esp_timer log
)
