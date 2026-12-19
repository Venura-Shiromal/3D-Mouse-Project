#include "wifi_ws.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include "config.h"
#include "imu_tracker.h"

// Wi-Fi SoftAP configuration
static const char *TAG = "GLOVE_AP_WS";

static httpd_handle_t s_ws_server;
static int s_ws_client_fd = -1;
static SemaphoreHandle_t s_ws_mutex;

typedef struct {
    httpd_handle_t hd;
    int fd;
    char line[GLOVE_WS_LINE_MAX_LEN];
} ws_async_msg_t;

// Event handler for Wi-Fi SoftAP events
static void wifi_ap_event_handler(void *arg, esp_event_base_t event_base,
                                  int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;

    // Connecting a client
    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "Client connected to AP, MAC: " MACSTR ", AID=%d",
                 MAC2STR(event->mac), event->aid);
    // Disconnecting a client
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)event_data;
        ESP_LOGI(TAG, "Client disconnected from AP, MAC: " MACSTR ", AID=%d",
                 MAC2STR(event->mac), event->aid);
    }
}

// Event handler for IP events
static void wifi_ap_ip_event_handler(void *arg, esp_event_base_t event_base,
                                     int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;

    // Assignining an IP to a client
    if (event_id == IP_EVENT_ASSIGNED_IP_TO_CLIENT) {
        ip_event_assigned_ip_to_client_t *event = (ip_event_assigned_ip_to_client_t *)event_data;
        ESP_LOGI(TAG, "WebSocket client assigned IP: " IPSTR, IP2STR(&event->ip));
    }
}

// Wifi SoftAP and Websocket server initialization
void wifi_ws_init_softap(void)
{
    // Initialize default TCP/IP stack and event loop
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
    // Configure Wi-Fi SoftAP settings
    wifi_config_t wifi_config = {
        .ap = {
            .ssid = GLOVE_AP_SSID,
            .ssid_len = strlen(GLOVE_AP_SSID),
            .channel = GLOVE_AP_CHANNEL,
            .password = GLOVE_AP_PASS,
            .max_connection = GLOVE_AP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .required = false,
            },
        },
    };

    // Start Wi-Fi SoftAP
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "SoftAP ready -> SSID: %s | WebSocket: ws://192.168.4.1/ws", GLOVE_AP_SSID);
}

// WebSocket server callback for post-handshake actions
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

// WebSocket server handler for incoming messages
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
        if (s_ws_mutex &&
            xSemaphoreTake(s_ws_mutex, pdMS_TO_TICKS(GLOVE_WS_MUTEX_WAIT_MS)) == pdTRUE) {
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
        
        // Handle calibration request from WebSocket client
        if (ws_pkt.type == HTTPD_WS_TYPE_TEXT && strcmp((char *)buf, "CALIBRATE") == 0) {
            imu_request_calibration("WebSocket");
        }
        free(buf);
    }
    return ESP_OK;
}

// WebSocket close callback
static void ws_close_cb(httpd_handle_t hd, int sockfd)
{
    (void)hd;
    if (s_ws_mutex &&
        xSemaphoreTake(s_ws_mutex, pdMS_TO_TICKS(GLOVE_WS_MUTEX_WAIT_MS)) == pdTRUE) {
        if (sockfd == s_ws_client_fd) {
            s_ws_client_fd = -1;
            ESP_LOGI(TAG, "WebSocket client disconnected (fd=%d)", sockfd);
        }
        xSemaphoreGive(s_ws_mutex);
    }
}

// Start the WebSocket server
esp_err_t wifi_ws_start_server(void)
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

    // Register WebSocket URI handler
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
    if (s_ws_mutex &&
        xSemaphoreTake(s_ws_mutex, pdMS_TO_TICKS(GLOVE_WS_CLIENT_FD_WAIT_MS)) == pdTRUE) {
        client_fd = s_ws_client_fd;
        xSemaphoreGive(s_ws_mutex);
    }
    return client_fd;
}

static void ws_send_work_cb(void *arg)
{
    ws_async_msg_t *msg = (ws_async_msg_t *)arg;
    if (!msg) {
        return;
    }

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

// Stream data over the websocket
void ws_send_line(const char *line)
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
        ESP_LOGW(TAG, "Failed to allocate asynchronous WebSocket message");
        return;
    }

    msg->hd = s_ws_server;
    msg->fd = target_fd;
    snprintf(msg->line, sizeof(msg->line), "%s", line);

    esp_err_t err = httpd_queue_work(s_ws_server, ws_send_work_cb, msg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to queue WebSocket send: %s", esp_err_to_name(err));
        free(msg);
    }
}
