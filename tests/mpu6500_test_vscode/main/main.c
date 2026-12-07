#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_SCL_GPIO GPIO_NUM_5
#define I2C_SDA_GPIO GPIO_NUM_4
#define MPU6500_I2C_ADDRESS 0x68
#define MPU6500_WHO_AM_I_REG 0x75
#define MPU6500_PWR_MGMT_1_REG 0x6B
#define MPU6500_ACCEL_XOUT_H_REG 0x3B

static const char *TAG = "mpu6500_test";

static int16_t read_int16_be(const uint8_t *data)
{
    return (int16_t)(((uint16_t)data[0] << 8) | data[1]);
}

void app_main(void)
{
    const i2c_master_bus_config_t bus_config = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_NUM_0,
        .scl_io_num = I2C_SCL_GPIO,
        .sda_io_num = I2C_SDA_GPIO,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    i2c_master_bus_handle_t bus_handle;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus_handle));

    const i2c_device_config_t device_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = MPU6500_I2C_ADDRESS,
        .scl_speed_hz = 100000,
    };

    i2c_master_dev_handle_t device_handle;
    ESP_ERROR_CHECK(
        i2c_master_bus_add_device(bus_handle, &device_config, &device_handle));

    uint8_t reg = MPU6500_WHO_AM_I_REG;
    uint8_t who_am_i = 0;
    ESP_ERROR_CHECK(i2c_master_transmit_receive(
        device_handle, &reg, 1, &who_am_i, 1, 1000));
    ESP_LOGI(TAG, "WHO_AM_I: 0x%02X", who_am_i);

    if (who_am_i != 0x70) {
        ESP_LOGE(TAG, "Unexpected chip ID (expected 0x70); check wiring, address, and sensor model.");
        return;
    }

    const uint8_t wake_command[] = {MPU6500_PWR_MGMT_1_REG, 0x00};
    ESP_ERROR_CHECK(
        i2c_master_transmit(device_handle, wake_command, sizeof(wake_command), 1000));
    vTaskDelay(pdMS_TO_TICKS(100));

    while (true) {
        uint8_t data[14];
        reg = MPU6500_ACCEL_XOUT_H_REG;
        ESP_ERROR_CHECK(i2c_master_transmit_receive(
            device_handle, &reg, 1, data, sizeof(data), 1000));

        const int16_t accel_x = read_int16_be(&data[0]);
        const int16_t accel_y = read_int16_be(&data[2]);
        const int16_t accel_z = read_int16_be(&data[4]);
        const int16_t temperature = read_int16_be(&data[6]);
        const int16_t gyro_x = read_int16_be(&data[8]);
        const int16_t gyro_y = read_int16_be(&data[10]);
        const int16_t gyro_z = read_int16_be(&data[12]);

        ESP_LOGI(TAG,
                 "Accel raw: X=%d Y=%d Z=%d | Gyro raw: X=%d Y=%d Z=%d | Temp: %.2f C",
                 accel_x, accel_y, accel_z, gyro_x, gyro_y, gyro_z,
                 (float)temperature / 333.87f + 21.0f);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
