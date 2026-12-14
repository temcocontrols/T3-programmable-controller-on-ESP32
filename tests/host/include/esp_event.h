#pragma once
#include <stdint.h>
#include "esp_err.h"

typedef const char *esp_event_base_t;
typedef void (*esp_event_handler_t)(void *arg, esp_event_base_t event_base,
                                    int32_t event_id, void *event_data);

extern const char wifi_event_base[];
extern const char ip_event_base[];
#define WIFI_EVENT ((esp_event_base_t)wifi_event_base)
#define IP_EVENT   ((esp_event_base_t)ip_event_base)
#define ESP_EVENT_ANY_ID (-1)

esp_err_t esp_event_loop_create_default(void);
esp_err_t esp_event_handler_register(esp_event_base_t event_base, int32_t event_id,
                                     esp_event_handler_t event_handler, void *event_handler_arg);
