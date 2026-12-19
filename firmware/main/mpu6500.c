#include "mpu6500.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "config.h"

static const char *TAG = "MPU6500";

// Write a single byte to a register of the MPU-6500 sensor
static esp_err_t mpu_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    uint8_t data[2] = {reg, val};
    return i2c_master_transmit(dev, data, sizeof(data),
                               pdMS_TO_TICKS(GLOVE_I2C_TIMEOUT_MS));
}

// Read multiple registers from the MPU-6500 sensor
static esp_err_t mpu_read_regs(i2c_master_dev_handle_t dev, uint8_t start_reg,
                               uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &start_reg, 1, buf, len,
                                       pdMS_TO_TICKS(GLOVE_I2C_TIMEOUT_MS));
}

// Initialize the MPU-6500 sensor
esp_err_t mpu6500_init(i2c_master_dev_handle_t dev)
{
    // Check WHO_AM_I register to verify communication with the sensor
    uint8_t who_am_i = 0;
    ESP_ERROR_CHECK(mpu_read_regs(dev, REG_WHO_AM_I, &who_am_i, 1));
    ESP_LOGI(TAG, "MPU-6500 WHO_AM_I = 0x%02X", who_am_i);
    if (who_am_i != 0x70) {
        ESP_LOGE(TAG, "Unexpected MPU-6500 WHO_AM_I value 0x%02X (expected 0x70)", who_am_i);
        return ESP_ERR_NOT_FOUND;
    }

    // Wake up the MPU-6500 and configure its settings
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_PWR_MGMT_1, 0x01));
    vTaskDelay(pdMS_TO_TICKS(GLOVE_MPU_STARTUP_DELAY_MS));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_SMPLRT_DIV, 19));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_CONFIG, 0x03));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_GYRO_CONFIG, 0x00));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_ACCEL_CONFIG, 0x00));

    return ESP_OK;
}

// Read scaled accelerometer and gyroscope data from the MPU-6500 sensor
esp_err_t mpu6500_read_scaled(i2c_master_dev_handle_t dev,
                              float *ax_g, float *ay_g, float *az_g,
                              float *gx_dps, float *gy_dps, float *gz_dps)
{
    // Read raw accelerometer and gyroscope data from the MPU-6500
    uint8_t raw[14];
    esp_err_t err = mpu_read_regs(dev, REG_ACCEL_XOUT_H, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }

    // Convert raw data to signed 16-bit integers and scale to physical units
    int16_t ax = (int16_t)((raw[0] << 8) | raw[1]);
    int16_t ay = (int16_t)((raw[2] << 8) | raw[3]);
    int16_t az = (int16_t)((raw[4] << 8) | raw[5]);
    int16_t gx = (int16_t)((raw[8] << 8) | raw[9]);
    int16_t gy = (int16_t)((raw[10] << 8) | raw[11]);
    int16_t gz = (int16_t)((raw[12] << 8) | raw[13]);

    *ax_g = (float)ax / 16384.0f;
    *ay_g = (float)ay / 16384.0f;
    *az_g = (float)az / 16384.0f;

    *gx_dps = (float)gx / 131.0f;
    *gy_dps = (float)gy / 131.0f;
    *gz_dps = (float)gz / 131.0f;

    return ESP_OK;
}
