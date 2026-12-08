// Calibration and orientation estimation for MPU6500 IMU sensor using I2C on ESP32

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_SCL_GPIO GPIO_NUM_4
#define I2C_SDA_GPIO GPIO_NUM_5
#define MPU6500_I2C_ADDRESS 0x68
#define MPU6500_WHO_AM_I_REG 0x75
#define MPU6500_PWR_MGMT_1_REG 0x6B
#define MPU6500_ACCEL_XOUT_H_REG 0x3B

#define RAD_TO_DEG 57.2957795f

static const char *TAG = "Sensor";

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

    // Startup Gyro Bias Calibration (~2 seconds): keep sensor motionless
    ESP_LOGI(TAG, "Calibrating gyro bias... keep sensor motionless");
    const int cal_samples = 400;
    float gyro_bias_x = 0.0f;
    float gyro_bias_y = 0.0f;
    float gyro_bias_z = 0.0f;
    uint8_t data[14];

    for (int i = 0; i < cal_samples; i++) {
        reg = MPU6500_ACCEL_XOUT_H_REG;
        ESP_ERROR_CHECK(i2c_master_transmit_receive(
            device_handle, &reg, 1, data, sizeof(data), 1000));
        gyro_bias_x += (float)read_int16_be(&data[8]);
        gyro_bias_y += (float)read_int16_be(&data[10]);
        gyro_bias_z += (float)read_int16_be(&data[12]);
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    gyro_bias_x /= (float)cal_samples;
    gyro_bias_y /= (float)cal_samples;
    gyro_bias_z /= (float)cal_samples;
    ESP_LOGI(TAG, "Gyro bias ready: bx=%.2f by=%.2f bz=%.2f",
             gyro_bias_x, gyro_bias_y, gyro_bias_z);

    // Initialize roll and pitch from current resting gravity vector
    reg = MPU6500_ACCEL_XOUT_H_REG;
    ESP_ERROR_CHECK(i2c_master_transmit_receive(
        device_handle, &reg, 1, data, sizeof(data), 1000));
    float init_ax = (float)read_int16_be(&data[0]) / 16384.0f;
    float init_ay = (float)read_int16_be(&data[2]) / 16384.0f;
    float init_az = (float)read_int16_be(&data[4]) / 16384.0f;

    float roll = atan2f(init_ay, init_az) * RAD_TO_DEG;
    float pitch = atan2f(-init_ax, sqrtf(init_ay * init_ay + init_az * init_az)) * RAD_TO_DEG;
    float yaw = 0.0f;

    int64_t last_time_us = esp_timer_get_time();
    int print_divider = 0;

    while (true) {
        reg = MPU6500_ACCEL_XOUT_H_REG;
        ESP_ERROR_CHECK(i2c_master_transmit_receive(
            device_handle, &reg, 1, data, sizeof(data), 1000));

        int64_t now_us = esp_timer_get_time();
        float dt = (float)(now_us - last_time_us) / 1000000.0f;
        last_time_us = now_us;
        if (dt <= 0.0f || dt > 0.1f) {
            dt = 0.01f;
        }

        float ax = (float)read_int16_be(&data[0]) / 16384.0f;
        float ay = (float)read_int16_be(&data[2]) / 16384.0f;
        float az = (float)read_int16_be(&data[4]) / 16384.0f;

        float gx = ((float)read_int16_be(&data[8]) - gyro_bias_x) / 131.0f;
        float gy = ((float)read_int16_be(&data[10]) - gyro_bias_y) / 131.0f;
        float gz = ((float)read_int16_be(&data[12]) - gyro_bias_z) / 131.0f;

        if (fabsf(gz) < 0.35f) {
            gz = 0.0f;
        }

        float accel_roll = atan2f(ay, az) * RAD_TO_DEG;
        float accel_pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * RAD_TO_DEG;

        roll = 0.98f * (roll + gx * dt) + 0.02f * accel_roll;
        pitch = 0.98f * (pitch + gy * dt) + 0.02f * accel_pitch;
        yaw += gz * dt;

        // Stream ~50 Hz for browser visualizer
        if (++print_divider >= 2) {
            print_divider = 0;
            printf("RPY:%.2f,%.2f,%.2f\n", roll, pitch, yaw);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}