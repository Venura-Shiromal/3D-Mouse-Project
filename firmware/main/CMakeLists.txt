idf_component_register(
    SRCS
        "main.c"
        "wifi_ws.c"
        "mpu6500.c"
        "finger_inputs.c"
        "imu_tracker.c"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_event esp_netif nvs_flash esp_http_server esp_driver_i2c esp_driver_gpio esp_timer esp_hw_support
)