#include <stdio.h>
#include <stdbool.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"

// -------- I2C & MPU-6500 Config --------
#define I2C_SCL_IO           GPIO_NUM_4
#define I2C_SDA_IO           GPIO_NUM_5
#define I2C_FREQ_HZ          100000
#define MPU6500_ADDR         0x68

#define REG_PWR_MGMT_1       0x6B
#define REG_SMPLRT_DIV       0x19
#define REG_CONFIG           0x1A
#define REG_GYRO_CONFIG      0x1B
#define REG_ACCEL_CONFIG     0x1C
#define REG_ACCEL_XOUT_H     0x3B
#define REG_WHO_AM_I         0x75

#define RAD_TO_DEG           57.2957795f
#define GZ_DEADBAND_DPS      0.60f
#define CAL_SAMPLES          800
#define LOOP_PERIOD_MS       20

static const char *TAG = "mpu6500_browser_integration";

static esp_err_t mpu_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    uint8_t data[2] = {reg, val};
    return i2c_master_transmit(dev, data, sizeof(data), pdMS_TO_TICKS(100));
}

static esp_err_t mpu_read_regs(i2c_master_dev_handle_t dev, uint8_t start_reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &start_reg, 1, buf, len, pdMS_TO_TICKS(100));
}

static esp_err_t mpu6500_init(i2c_master_dev_handle_t dev)
{
    uint8_t who_am_i = 0;
    ESP_ERROR_CHECK(mpu_read_regs(dev, REG_WHO_AM_I, &who_am_i, 1));
    ESP_LOGI(TAG, "MPU-6500 WHO_AM_I = 0x%02X", who_am_i);

    // Wake up device and select best available clock source
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_PWR_MGMT_1, 0x01));
    vTaskDelay(pdMS_TO_TICKS(50));

    // ~50 Hz sample rate (1 kHz / (1 + 19)) with DLPF enabled
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_SMPLRT_DIV, 19));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_CONFIG, 0x03));
    // Gyro +/- 250 dps (131 LSB/(deg/s))
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_GYRO_CONFIG, 0x00));
    // Accel +/- 2g (16384 LSB/g)
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_ACCEL_CONFIG, 0x00));

    return ESP_OK;
}

static esp_err_t mpu6500_read_scaled(i2c_master_dev_handle_t dev,
                                     float *ax_g, float *ay_g, float *az_g,
                                     float *gx_dps, float *gy_dps, float *gz_dps)
{
    uint8_t raw[14];
    esp_err_t err = mpu_read_regs(dev, REG_ACCEL_XOUT_H, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }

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

static float wrap_deg_180(float angle)
{
    while (angle > 180.0f) angle -= 360.0f;
    while (angle < -180.0f) angle += 360.0f;
    return angle;
}

static void imu_stream_task(void *arg)
{
    i2c_master_dev_handle_t mpu_dev = (i2c_master_dev_handle_t)arg;

    ESP_LOGI(TAG, "Hold sensor still for startup gyro bias calibration (%d samples)...", CAL_SAMPLES);
    double sum_gx = 0.0, sum_gy = 0.0, sum_gz = 0.0;
    int valid_cal = 0;

    for (int i = 0; i < CAL_SAMPLES; i++) {
        float ax, ay, az, gx, gy, gz;
        if (mpu6500_read_scaled(mpu_dev, &ax, &ay, &az, &gx, &gy, &gz) == ESP_OK) {
            sum_gx += gx;
            sum_gy += gy;
            sum_gz += gz;
            valid_cal++;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    float bias_gx = (valid_cal > 0) ? (float)(sum_gx / valid_cal) : 0.0f;
    float bias_gy = (valid_cal > 0) ? (float)(sum_gy / valid_cal) : 0.0f;
    float bias_gz = (valid_cal > 0) ? (float)(sum_gz / valid_cal) : 0.0f;

    ESP_LOGI(TAG, "Gyro bias ready: gx=%.3f gy=%.3f gz=%.3f", bias_gx, bias_gy, bias_gz);

    float roll = 0.0f;
    float pitch = 0.0f;
    float yaw = 0.0f;
    bool initialized = false;

    TickType_t last_wake = xTaskGetTickCount();
    const float alpha = 0.96f;

    while (1) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(LOOP_PERIOD_MS));

        float ax, ay, az, gx, gy, gz;
        if (mpu6500_read_scaled(mpu_dev, &ax, &ay, &az, &gx, &gy, &gz) != ESP_OK) {
            continue;
        }

        gx -= bias_gx;
        gy -= bias_gy;
        gz -= bias_gz;

        if (fabsf(gz) < GZ_DEADBAND_DPS) {
            gz = 0.0f;
        }

        float dt = (float)LOOP_PERIOD_MS / 1000.0f;
        float accel_roll = atan2f(ay, az) * RAD_TO_DEG;
        float accel_pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * RAD_TO_DEG;

        if (!initialized) {
            roll = accel_roll;
            pitch = accel_pitch;
            yaw = 0.0f;
            initialized = true;
        } else {
            roll = wrap_deg_180(alpha * (roll + gx * dt) + (1.0f - alpha) * accel_roll);
            pitch = wrap_deg_180(alpha * (pitch + gy * dt) + (1.0f - alpha) * accel_pitch);
            yaw = wrap_deg_180(yaw + gz * dt);
        }

        printf("RPY:%.2f,%.2f,%.2f\n", roll, pitch, yaw);
    }
}

void app_main(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = I2C_SDA_IO,
        .scl_io_num = I2C_SCL_IO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus_handle = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus_handle));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = MPU6500_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
    i2c_master_dev_handle_t mpu_dev = NULL;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &mpu_dev));

    ESP_ERROR_CHECK(mpu6500_init(mpu_dev));

    xTaskCreate(imu_stream_task, "imu_stream_task", 4096, mpu_dev, 5, NULL);
}