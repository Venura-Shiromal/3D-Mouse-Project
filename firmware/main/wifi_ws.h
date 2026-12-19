#ifndef WIFI_WS_H
#define WIFI_WS_H

#include "esp_err.h"

void wifi_ws_init_softap(void);
esp_err_t wifi_ws_start_server(void);
void ws_send_line(const char *line);

#endif
