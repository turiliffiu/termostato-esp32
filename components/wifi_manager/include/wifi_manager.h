// WiFi station con riconnessione automatica. Non blocca mai il chiamante.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t wifi_manager_start(const char *ssid, const char *password);
bool wifi_manager_is_connected(void);
int wifi_manager_rssi(void);                       // dBm, 0 se non connesso
void wifi_manager_get_ip(char *buf, size_t len);   // "-" se non connesso
