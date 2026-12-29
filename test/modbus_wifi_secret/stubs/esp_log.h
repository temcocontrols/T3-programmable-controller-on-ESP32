#pragma once
#include <stdio.h>
#define ESP_LOGI(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGE ESP_LOGI
#define ESP_LOGW ESP_LOGI
#define ESP_LOGD ESP_LOGI
#define ESP_LOG_NONE 0
static inline void esp_log_level_set(const char *tag, int level) { (void)tag; (void)level; }
