#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

// Configuration
#define I2C_MASTER_SCL_IO      GPIO_NUM_5
#define I2C_MASTER_SDA_IO      GPIO_NUM_4
#define I2C_MASTER_NUM         I2C_NUM_0
#define I2C_MASTER_FREQ_HZ     400000

// Address Mapping
#define MPU6500_ADDR           0x68
#define MPU6500_WHO_AM_I       0x75
#define MPU6500_PWR_MGMT_1     0x6B
#define MPU6500_ACCEL_XOUT_H   0x3B

static const char *TAG = "MPU6500";

void app_main(void)
{
	// I2C Bus Configuration
	i2c_master_bus_config_t bus_cfg = {
    .clk_source = I2C_CLK_SRC_DEFAULT,
    .i2c_port = I2C_MASTER_NUM,
    .scl_io_num = I2C_MASTER_SCL_IO,
    .sda_io_num = I2C_MASTER_SDA_IO,
    .glitch_ignore_cnt = 7,
    .flags.enable_internal_pullup = true,
	};

	i2c_master_bus_handle_t bus_handle;
	ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus_handle));
	
	// Device Configuration
	i2c_device_config_t dev_cfg = {
    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
    .device_address = MPU6500_ADDR,
    .scl_speed_hz = I2C_MASTER_FREQ_HZ,
	};
	
	i2c_master_dev_handle_t dev_handle;
	ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &dev_handle));

	// CHECK who_am_i register
	uint8_t reg = MPU6500_WHO_AM_I;
	uint8_t who = 0;
	ESP_ERROR_CHECK(i2c_master_transmit_receive(dev_handle, &reg, 1, &who, 1, -1));
	ESP_LOGI(TAG, "WHO_AM_I = 0x%02X", who);

	if (who != 0x70) {
	    ESP_LOGE(TAG, "Expected 0x70 for MPU-6500. Check wiring, address, or sensor model.");
	    return;
	}
	
	// Waking Sensor
	uint8_t wake_cmd[2] = {MPU6500_PWR_MGMT_1, 0x00};
	ESP_ERROR_CHECK(i2c_master_transmit(dev_handle, wake_cmd, 2, -1));
	vTaskDelay(pdMS_TO_TICKS(100));
	
	// MAIN
	while(true){
		
		// Writing Sensor Output to data buffer
		uint8_t data[14];
   		reg = MPU6500_ACCEL_XOUT_H;
	    ESP_ERROR_CHECK(i2c_master_transmit_receive(dev_handle, &reg, 1, data, 14, -1));
		
		// Serial Output
		int16_t accel_x = (data[0] << 8) | data[1];
	    int16_t accel_y = (data[2] << 8) | data[3];
	    int16_t accel_z = (data[4] << 8) | data[5];
	    int16_t temp_raw = (data[6] << 8) | data[7];
	    int16_t gyro_x  = (data[8] << 8) | data[9];
	    int16_t gyro_y  = (data[10] << 8) | data[11];
	    int16_t gyro_z  = (data[12] << 8) | data[13];
		
		// Celsius Conversion
		float temp_c = (temp_raw / 340.0f) + 36.53f;
		
		// Log Output
		ESP_LOGI(TAG, "Accel: X=%d Y=%d Z=%d | Gyro: X=%d Y=%d Z=%d | Temp: %.2f C",
        accel_x, accel_y, accel_z, gyro_x, gyro_y, gyro_z, temp_c);
		
		vTaskDelay(pdMS_TO_TICKS(500));
	}	
}