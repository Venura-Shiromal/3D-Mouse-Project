#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_mac.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"

// -------- Wi-Fi SoftAP Config --------
#define AP_SSID              "MPU-6500-Test"
#define AP_PASS              "esp32s3_test"
#define AP_CHANNEL           1
#define MAX_STA_CONN         4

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
#define GZ_DEADBAND_DPS      1.20f
#define CAL_SAMPLES          800
#define LOOP_PERIOD_MS       50
#define IMU_SAMPLE_PERIOD_MS 10
#define FINGER_DEBOUNCE_MS   25
#define FINGER_SAMPLE_MS     5

static const char *TAG = "GLOVE_AP_WS";

static httpd_handle_t s_ws_server = NULL;
static int s_ws_client_fd = -1;
static SemaphoreHandle_t s_ws_mutex = NULL;
static portMUX_TYPE s_calibration_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_calibration_requested;
static bool s_calibration_in_progress;

static const gpio_num_t s_finger_gpios[] = {
    GPIO_NUM_1,  // Index
    GPIO_NUM_42, // Middle
    GPIO_NUM_2,  // Pinky
};

typedef struct {
    bool candidate_active;
    bool stable_active;
    int64_t candidate_since_us;
} finger_debounce_t;

static finger_debounce_t s_finger_debounce[3];
static uint8_t s_finger_states[3];
static portMUX_TYPE s_finger_states_mux = portMUX_INITIALIZER_UNLOCKED;

typedef struct {
    httpd_handle_t hd;
    int fd;
    char line[64];
} ws_async_msg_t;

// -------- SoftAP Event Handler --------
static void wifi_ap_event_handler(void *arg, esp_event_base_t event_base,
                                  int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;

    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "Client connected to AP, MAC: " MACSTR ", AID=%d",
                 MAC2STR(event->mac), event->aid);
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)event_data;
        ESP_LOGI(TAG, "Client disconnected from AP, MAC: " MACSTR ", AID=%d",
                 MAC2STR(event->mac), event->aid);
    }
}

static void wifi_ap_ip_event_handler(void *arg, esp_event_base_t event_base,
                                     int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;

    if (event_id == IP_EVENT_ASSIGNED_IP_TO_CLIENT) {
        ip_event_assigned_ip_to_client_t *event = (ip_event_assigned_ip_to_client_t *)event_data;
        ESP_LOGI(TAG, "WebSocket client assigned IP: " IPSTR, IP2STR(&event->ip));
    }
}

static void wifi_init_softap(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_ap_event_handler,
                                                        NULL,
                                                        NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_ASSIGNED_IP_TO_CLIENT,
                                                        &wifi_ap_ip_event_handler,
                                                        NULL,
                                                        NULL));

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = AP_SSID,
            .ssid_len = strlen(AP_SSID),
            .channel = AP_CHANNEL,
            .password = AP_PASS,
            .max_connection = MAX_STA_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .required = false,
            },
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "SoftAP ready -> SSID: %s | WebSocket: ws://192.168.4.1/ws", AP_SSID);
}

// -------- WebSocket Server --------
static esp_err_t ws_post_handshake_cb(httpd_req_t *req)
{
    int sockfd = httpd_req_to_sockfd(req);

    if (xSemaphoreTake(s_ws_mutex, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }
    s_ws_client_fd = sockfd;
    xSemaphoreGive(s_ws_mutex);

    ESP_LOGI(TAG, "WebSocket client connected (fd=%d)", sockfd);
    return ESP_OK;
}

static void request_calibration(const char *source)
{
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

static void serial_command_task(void *arg)
{
    (void)arg;
    char line[64];

    while (1) {
        if (!fgets(line, sizeof(line), stdin)) {
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        line[strcspn(line, "\r\n")] = '\0';
        if (strcmp(line, "CALIBRATE") == 0) {
            request_calibration("USB Serial");
        }
    }
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    int sockfd = httpd_req_to_sockfd(req);

    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));

    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) {
        return ret;
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        if (s_ws_mutex && xSemaphoreTake(s_ws_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            if (s_ws_client_fd == sockfd) {
                s_ws_client_fd = -1;
            }
            xSemaphoreGive(s_ws_mutex);
        }
        return ESP_OK;
    }

    if (ws_pkt.len > 0) {
        uint8_t *buf = malloc(ws_pkt.len + 1);
        if (!buf) {
            return ESP_ERR_NO_MEM;
        }
        ws_pkt.payload = buf;
        ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
        if (ret != ESP_OK) {
            free(buf);
            return ret;
        }

        buf[ws_pkt.len] = '\0';
        while (ws_pkt.len > 0 &&
               (buf[ws_pkt.len - 1] == '\r' || buf[ws_pkt.len - 1] == '\n')) {
            buf[--ws_pkt.len] = '\0';
        }

        if (ws_pkt.type == HTTPD_WS_TYPE_TEXT && strcmp((char *)buf, "CALIBRATE") == 0) {
            request_calibration("WebSocket");
        }
        free(buf);
    }
    return ESP_OK;
}

static void ws_close_cb(httpd_handle_t hd, int sockfd)
{
    (void)hd;
    if (s_ws_mutex && xSemaphoreTake(s_ws_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (sockfd == s_ws_client_fd) {
            s_ws_client_fd = -1;
            ESP_LOGI(TAG, "WebSocket client disconnected (fd=%d)", sockfd);
        }
        xSemaphoreGive(s_ws_mutex);
    }
}

static esp_err_t start_ws_server(void)
{
    if (!s_ws_mutex) {
        s_ws_mutex = xSemaphoreCreateMutex();
    }
    if (!s_ws_mutex) {
        ESP_LOGE(TAG, "Failed to create WebSocket client mutex");
        return ESP_ERR_NO_MEM;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.close_fn = ws_close_cb;

    esp_err_t err = httpd_start(&s_ws_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP/WebSocket server: %s", esp_err_to_name(err));
        return err;
    }

    httpd_uri_t ws_uri = {
        .uri = "/ws",
        .method = HTTP_GET,
        .handler = ws_handler,
        .user_ctx = NULL,
        .is_websocket = true,
        .ws_post_handshake_cb = ws_post_handshake_cb
    };
    err = httpd_register_uri_handler(s_ws_server, &ws_uri);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register WebSocket endpoint /ws: %s", esp_err_to_name(err));
        httpd_stop(s_ws_server);
        s_ws_server = NULL;
        return err;
    }

    ESP_LOGI(TAG, "WebSocket server listening on /ws");
    return ESP_OK;
}

static int get_ws_client_fd(void)
{
    int client_fd = -1;
    if (s_ws_mutex && xSemaphoreTake(s_ws_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        client_fd = s_ws_client_fd;
        xSemaphoreGive(s_ws_mutex);
    }
    return client_fd;
}

static void ws_send_work_cb(void *arg)
{
    ws_async_msg_t *msg = (ws_async_msg_t *)arg;
    if (!msg) return;

    if (msg->hd && msg->fd >= 0) {
        httpd_ws_frame_t pkt = {
            .payload = (uint8_t *)msg->line,
            .len = strlen(msg->line),
            .type = HTTPD_WS_TYPE_TEXT,
            .final = true
        };

        esp_err_t err = httpd_ws_send_frame_async(msg->hd, msg->fd, &pkt);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "WS send failed on fd=%d: %s", msg->fd, esp_err_to_name(err));
        }
    }

    free(msg);
}

static void send_rpy_ws(const char *line)
{
    if (!s_ws_server || !line) {
        return;
    }

    int target_fd = get_ws_client_fd();
    if (target_fd < 0) {
        return;
    }

    ws_async_msg_t *msg = malloc(sizeof(ws_async_msg_t));
    if (!msg) {
        return;
    }

    msg->hd = s_ws_server;
    msg->fd = target_fd;
    snprintf(msg->line, sizeof(msg->line), "%s", line);

    if (httpd_queue_work(s_ws_server, ws_send_work_cb, msg) != ESP_OK) {
        free(msg);
    }
}

static void finger_gpio_init(void)
{
    const uint64_t pin_mask =
        (1ULL << GPIO_NUM_1) |
        (1ULL << GPIO_NUM_42) |
        (1ULL << GPIO_NUM_2);
    gpio_config_t config = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&config));

    int64_t now_us = esp_timer_get_time();
    for (size_t i = 0; i < sizeof(s_finger_gpios) / sizeof(s_finger_gpios[0]); i++) {
        bool active = gpio_get_level(s_finger_gpios[i]) == 0;
        s_finger_debounce[i].candidate_active = active;
        s_finger_debounce[i].stable_active = active;
        s_finger_debounce[i].candidate_since_us = now_us;
        s_finger_states[i] = active ? 1 : 0;
    }
}

static void finger_gpio_task(void *arg)
{
    (void)arg;
    const int64_t debounce_us = FINGER_DEBOUNCE_MS * 1000;
    TickType_t sample_period = pdMS_TO_TICKS(FINGER_SAMPLE_MS);
    if (sample_period == 0) {
        sample_period = 1;
    }

    while (1) {
        int64_t now_us = esp_timer_get_time();
        for (size_t i = 0; i < sizeof(s_finger_gpios) / sizeof(s_finger_gpios[0]); i++) {
            bool active = gpio_get_level(s_finger_gpios[i]) == 0;
            finger_debounce_t *debounce = &s_finger_debounce[i];

            if (active != debounce->candidate_active) {
                debounce->candidate_active = active;
                debounce->candidate_since_us = now_us;
            } else if (active != debounce->stable_active &&
                       now_us - debounce->candidate_since_us >= debounce_us) {
                debounce->stable_active = active;
                taskENTER_CRITICAL(&s_finger_states_mux);
                s_finger_states[i] = active ? 1 : 0;
                taskEXIT_CRITICAL(&s_finger_states_mux);
            }
        }
        vTaskDelay(sample_period);
    }
}

static void get_finger_states(uint8_t states[3])
{
    taskENTER_CRITICAL(&s_finger_states_mux);
    memcpy(states, s_finger_states, sizeof(s_finger_states));
    taskEXIT_CRITICAL(&s_finger_states_mux);
}

// -------- MPU-6500 I2C Helpers --------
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
    if (who_am_i != 0x70) {
        ESP_LOGE(TAG, "Unexpected MPU-6500 WHO_AM_I value 0x%02X (expected 0x70)", who_am_i);
        return ESP_ERR_NOT_FOUND;
    }

    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_PWR_MGMT_1, 0x01));
    vTaskDelay(pdMS_TO_TICKS(50));

    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_SMPLRT_DIV, 19));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_CONFIG, 0x03));
    ESP_ERROR_CHECK(mpu_write_reg(dev, REG_GYRO_CONFIG, 0x00));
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

    float bias_gx = 0.0f;
    float bias_gy = 0.0f;
    float bias_gz = 0.0f;

    float roll = 0.0f;
    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll_reference = 0.0f;
    float pitch_reference = 0.0f;
    bool initialized = false;
    bool calibration_active = false;
    double sum_gx = 0.0;
    double sum_gy = 0.0;
    double sum_gz = 0.0;
    int calibration_samples = 0;
    int samples_since_stream = 0;

    TickType_t imu_period = pdMS_TO_TICKS(IMU_SAMPLE_PERIOD_MS);
    if (imu_period == 0) {
        imu_period = 1;
    }

    const float dt = (float)imu_period / (float)configTICK_RATE_HZ;
    const float alpha = powf(0.995f, (dt * 1000.0f) / LOOP_PERIOD_MS);
    int samples_per_stream = (int)lroundf((LOOP_PERIOD_MS / 1000.0f) / dt);
    if (samples_per_stream < 1) {
        samples_per_stream = 1;
    }

    TickType_t last_wake = xTaskGetTickCount();

    while (1) {
        vTaskDelayUntil(&last_wake, imu_period);

        if (!calibration_active) {
            bool calibration_requested;
            taskENTER_CRITICAL(&s_calibration_mux);
            calibration_requested = s_calibration_requested;
            s_calibration_requested = false;
            if (calibration_requested) {
                s_calibration_in_progress = true;
            }
            taskEXIT_CRITICAL(&s_calibration_mux);

            if (calibration_requested) {
                calibration_active = true;
                sum_gx = 0.0;
                sum_gy = 0.0;
                sum_gz = 0.0;
                calibration_samples = 0;
                ESP_LOGI(TAG, "Starting browser-requested gyro calibration (%d samples)", CAL_SAMPLES);
            }
        }

        float ax, ay, az, gx, gy, gz;
        esp_err_t err = mpu6500_read_scaled(mpu_dev, &ax, &ay, &az, &gx, &gy, &gz);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "MPU-6500 read failed: %s", esp_err_to_name(err));
            continue;
        }

        if (calibration_active) {
            sum_gx += gx;
            sum_gy += gy;
            sum_gz += gz;
            calibration_samples++;
        }

        gx -= bias_gx;
        gy -= bias_gy;
        gz -= bias_gz;

        if (fabsf(gz) < GZ_DEADBAND_DPS) {
            gz = 0.0f;
        }

        float accel_roll = atan2f(ay, az) * RAD_TO_DEG;
        float accel_pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * RAD_TO_DEG;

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

        if (calibration_active && calibration_samples >= CAL_SAMPLES) {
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
            send_rpy_ws("CAL_DONE\n");
        }

        samples_since_stream++;
        if (samples_since_stream < samples_per_stream) {
            continue;
        }
        samples_since_stream = 0;

        uint8_t fingers[3];
        get_finger_states(fingers);

        char line[64];
        int len = snprintf(line, sizeof(line), "RPY:%.2f,%.2f,%.2f,F:%u%u%u\n",
                           wrap_deg_180(roll - roll_reference),
                           wrap_deg_180(pitch - pitch_reference),
                           yaw,
                           (unsigned)fingers[0], (unsigned)fingers[1], (unsigned)fingers[2]);
        if (len > 0 && len < (int)sizeof(line)) {
            printf("%s", line);
            send_rpy_ws(line);
        }
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    wifi_init_softap();
    ESP_ERROR_CHECK(start_ws_server());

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

    finger_gpio_init();
    if (xTaskCreate(finger_gpio_task, "finger_gpio_task", 2048, NULL, 6, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create debounced finger GPIO task");
    }

    if (xTaskCreate(serial_command_task, "serial_command_task", 4096, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create USB Serial command task");
    }

    if (xTaskCreate(imu_stream_task, "imu_stream_task", 4096, mpu_dev, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create MPU-6500 streaming task");
    }
}