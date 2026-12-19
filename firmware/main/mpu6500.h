#ifndef MPU6500_H
#define MPU6500_H

#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

// MPU-6500 register addresses
#define REG_PWR_MGMT_1  0x6B
#define REG_SMPLRT_DIV  0x19
#define REG_CONFIG      0x1A
#define REG_GYRO_CONFIG 0x1B
#define REG_ACCEL_CONFIG 0x1C
#define REG_ACCEL_XOUT_H 0x3B
#define REG_WHO_AM_I    0x75

// Function prototype for MPU-6500 initialization
esp_err_t mpu6500_init(i2c_master_dev_handle_t dev);

// Function prototype for reading scaled data from MPU-6500
esp_err_t mpu6500_read_scaled(i2c_master_dev_handle_t dev,
                              float *ax_g, float *ay_g, float *az_g,
                              float *gx_dps, float *gy_dps, float *gz_dps);

#endif
