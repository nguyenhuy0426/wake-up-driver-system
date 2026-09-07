idf_component_register(
    SRCS "main.c" "can_rx.c" "dms_codec.c" "watchdog.c" "alert.c" "rx_gate.c" "boot.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_twai esp_driver_gpio freertos esp_timer log
)
