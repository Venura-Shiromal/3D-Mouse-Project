#include "imu_tracker.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "finger_inputs.h"
#include "mpu6500.h"
#include "wifi_ws.h"

#include "config.h"

static const char *TAG = "GLOVE_AP_WS";
static portMUX_TYPE s_calibration_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_calibration_requested;
static bool s_calibration_in_progress;

// Function to request gyro calibration from a source
void imu_request_calibration(const char *source)
{
    // Calibration request processing (one at a time)
    bool accepted = false;
    taskENTER_CRITICAL(&s_calibration_mux);
    if (!s_calibration_requested && !s_calibration_in_progress) {
        s_calibration_requested = true;
        accepted = true;
    }
    taskEXIT_CRITICAL(&s_calibration_mux);

    if (accepted) {
        ESP_LOGI(TAG, "%s requested gyro calibration", source);
    } else {
        ESP_LOGW(TAG, "Ignoring %s calibration request while calibration is active", source);
    }
}

// Task to handle serial commands from USB Serial input
void serial_command_task(void *arg)
{
    (void)arg;
    char line[64];

    while (1) {
        // Check if there's a line available from stdin else retry
        if (!fgets(line, sizeof(line), stdin)) {
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(GLOVE_SERIAL_POLL_MS));
            continue;
        }

        // Request gyro calibration if asked
        line[strcspn(line, "\r\n")] = '\0';
        if (strcmp(line, "CALIBRATE") == 0) {
            imu_request_calibration("USB Serial");
        }
    }
}

// Helper function to wrap angles to the range [-180, 180] degrees
static float wrap_deg_180(float angle)
{
    while (angle > 180.0f) {
        angle -= 360.0f;
    }
    while (angle < -180.0f) {
        angle += 360.0f;
    }
    return angle;
}

// Task to stream IMU data and finger states over USB Serial and WebSocket
void imu_stream_task(void *arg)
{
    // Cast the argument to the I2C device handle
    i2c_master_dev_handle_t mpu_dev = (i2c_master_dev_handle_t)arg;

    // Gyro drift biases
    float bias_gx = 0.0f;
    float bias_gy = 0.0f;
    float bias_gz = 0.0f;

    // Orientation angles
    float roll = 0.0f;
    float pitch = 0.0f;
    float yaw = 0.0f;

    // Reference angles (to make roll and pitch relative to the initial orientation)
    float roll_reference = 0.0f;
    float pitch_reference = 0.0f;

    // Flags and variables for calibration and streaming
    bool initialized = false;
    bool calibration_active = false;
    double sum_gx = 0.0;
    double sum_gy = 0.0;
    double sum_gz = 0.0;
    int calibration_samples = 0;
    int samples_since_stream = 0;

    // Calculate the IMU sampling period in ticks
    TickType_t imu_period = pdMS_TO_TICKS(GLOVE_IMU_PERIOD_MS);
    if (imu_period == 0) {
        imu_period = 1;
    }

    // Calculate the time step for the IMU update and the complementary filter alpha based on the loop period
    const float dt = (float)imu_period / (float)configTICK_RATE_HZ;
    const float alpha = powf(GLOVE_FILTER_BASE_ALPHA,
                             (dt * 1000.0f) / GLOVE_FILTER_BASE_PERIOD_MS);
    int samples_per_stream = (int)lroundf((GLOVE_STREAM_PERIOD_MS / 1000.0f) / dt);
    if (samples_per_stream < 1) {
        samples_per_stream = 1;
    }

    TickType_t last_wake = xTaskGetTickCount(); // Initialize the last wake time

    // Main loop for IMU data streaming and calibration handling
    while (1) {
        vTaskDelayUntil(&last_wake, imu_period); // Wait for the next IMU sample period

        // Handle calibration request
        if (!calibration_active) {
            bool calibration_requested;
            taskENTER_CRITICAL(&s_calibration_mux);
            calibration_requested = s_calibration_requested;
            s_calibration_requested = false;
            if (calibration_requested) {
                s_calibration_in_progress = true;
            }
            taskEXIT_CRITICAL(&s_calibration_mux);

            // Start calibration if requested
            if (calibration_requested) {
                calibration_active = true;
                sum_gx = 0.0;
                sum_gy = 0.0;
                sum_gz = 0.0;
                calibration_samples = 0;
                ESP_LOGI(TAG, "Starting browser-requested gyro calibration (%u samples)",
                         (unsigned)GLOVE_CALIBRATION_SAMPLES);
            }
        }

        // Read scaled accel and gyro data
        float ax, ay, az, gx, gy, gz;
        esp_err_t err = mpu6500_read_scaled(mpu_dev, &ax, &ay, &az, &gx, &gy, &gz);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "MPU-6500 read failed: %s", esp_err_to_name(err));
            continue;
        }

        // Accumulate gyro readings for calibration
        if (calibration_active) {
            sum_gx += gx;
            sum_gy += gy;
            sum_gz += gz;
            calibration_samples++;
        }

        // Apply gyro bias
        gx -= bias_gx;
        gy -= bias_gy;
        gz -= bias_gz;

        // Apply deadband to yaw axis
        if (fabsf(gz) < GLOVE_GZ_DEADBAND_DPS) {
            gz = 0.0f;
        }

        // Calculate roll and pitch from accelerometer data
        float accel_roll = atan2f(ay, az) * GLOVE_RAD_TO_DEG;
        float accel_pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * GLOVE_RAD_TO_DEG;

        // Update orientation angles using complementary filter
        if (!initialized) {
            roll = accel_roll;
            pitch = accel_pitch;
            yaw = 0.0f;
            roll_reference = roll;
            pitch_reference = pitch;
            initialized = true;
        } else {
            roll = wrap_deg_180(alpha * (roll + gx * dt) + (1.0f - alpha) * accel_roll);
            pitch = wrap_deg_180(alpha * (pitch + gy * dt) + (1.0f - alpha) * accel_pitch);
            yaw = wrap_deg_180(yaw + gz * dt);
        }

        // Complete calibration
        if (calibration_active && calibration_samples >= (int)GLOVE_CALIBRATION_SAMPLES) {
            bias_gx = (float)(sum_gx / calibration_samples);
            bias_gy = (float)(sum_gy / calibration_samples);
            bias_gz = (float)(sum_gz / calibration_samples);
            roll_reference = roll;
            pitch_reference = pitch;
            yaw = 0.0f;
            calibration_active = false;
            last_wake = xTaskGetTickCount();

            taskENTER_CRITICAL(&s_calibration_mux);
            s_calibration_in_progress = false;
            taskEXIT_CRITICAL(&s_calibration_mux);

            ESP_LOGI(TAG, "Gyro bias ready: gx=%.3f gy=%.3f gz=%.3f",
                     bias_gx, bias_gy, bias_gz);
            printf("CAL_DONE\n");
            fflush(stdout);
            ws_send_line("CAL_DONE\n");
        }

        // Sample counting
        samples_since_stream++;
        if (samples_since_stream < samples_per_stream) {
            continue;
        }
        samples_since_stream = 0;

        // Get finger states
        uint8_t fingers[3];
        get_finger_states(fingers);

        // Stream orientation and finger states
        char line[GLOVE_WS_LINE_MAX_LEN];
        int len = snprintf(line, sizeof(line), "RPY:%.2f,%.2f,%.2f,F:%u%u%u\n",
                           wrap_deg_180(roll - roll_reference),
                           wrap_deg_180(pitch - pitch_reference),
                           yaw,
                           (unsigned)fingers[0], (unsigned)fingers[1], (unsigned)fingers[2]);
        if (len > 0 && len < (int)sizeof(line)) {
            printf("%s", line);     // Send the line over USB Serial
            ws_send_line(line);     // Send the line over WebSocket
        }
    }
}
