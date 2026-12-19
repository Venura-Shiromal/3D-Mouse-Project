#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "config.h"
#include "finger_inputs.h"
#include "imu_tracker.h"
#include "mpu6500.h"
#include "wifi_ws.h"

static const char *TAG = "GLOVE_AP_WS";

void app_main(void)
{
    // Checking for NVS partition errors
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Initialize and start the WebSocket server
    wifi_ws_init_softap();
    ESP_ERROR_CHECK(wifi_ws_start_server());

    // Initialize I2C bus
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = GLOVE_I2C_SDA_GPIO,
        .scl_io_num = GLOVE_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus_handle = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus_handle));

    // Initialize MPU-6500 device on the I2C bus
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = GLOVE_MPU_ADDR,
        .scl_speed_hz = GLOVE_I2C_FREQ_HZ,
    };
    i2c_master_dev_handle_t mpu_dev = NULL;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &mpu_dev));

    // Initialize MPU-6500 sensor
    ESP_ERROR_CHECK(mpu6500_init(mpu_dev));

    // Initialize finger GPIO inputs
    finger_gpio_init();    

    // Create tasks for finger GPIO handling
    if (xTaskCreate(finger_gpio_task, "finger_gpio_task", 2048, NULL, 6, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create debounced finger GPIO task");
    }

    // Create tasks for USB Serial command handling
    if (xTaskCreate(serial_command_task, "serial_command_task", 4096, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create USB Serial command task");
    }
    
    // Create tasks for IMU streaming
    if (xTaskCreate(imu_stream_task, "imu_stream_task", 4096, mpu_dev, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create MPU-6500 streaming task");
    }
}
