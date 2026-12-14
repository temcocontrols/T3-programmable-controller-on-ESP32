#pragma once
#include "freertos/FreeRTOS.h"
static inline EventGroupHandle_t xEventGroupCreate(void) { return 0; }
static inline EventBits_t xEventGroupSetBits(EventGroupHandle_t g, EventBits_t b) { (void)g; return b; }
static inline EventBits_t xEventGroupClearBits(EventGroupHandle_t g, EventBits_t b) { (void)g;(void)b; return 0; }
static inline EventBits_t xEventGroupWaitBits(EventGroupHandle_t g, EventBits_t b, BaseType_t c, BaseType_t w, TickType_t t) { (void)g;(void)b;(void)c;(void)w;(void)t; return 0; }
