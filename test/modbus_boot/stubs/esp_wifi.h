#pragma once
#include "esp_err.h"
#define WIFI_PS_MIN_MODEM 1
typedef int wifi_mode_t;
typedef int wifi_interface_t;
typedef struct { int dummy; } wifi_config_t;
static inline esp_err_t esp_wifi_set_ps(int m){(void)m;return 0;}
