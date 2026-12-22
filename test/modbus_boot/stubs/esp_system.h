#pragma once
#include "esp_err.h"
void esp_restart(void);
static inline void esp_log_level_set(const char* t,int l){(void)t;(void)l;}
#define ESP_LOG_NONE 0
#define ESP_ERR_TIMEOUT 0x107
