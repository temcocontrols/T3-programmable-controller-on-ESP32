#pragma once
#include "freertos/FreeRTOS.h"
static inline BaseType_t xTaskCreate(void (*t)(void*), const char* n, unsigned s, void* a, unsigned p, TaskHandle_t* h) { (void)t;(void)n;(void)s;(void)a;(void)p; if(h) *h=0; return pdPASS; }
static inline void vTaskDelete(TaskHandle_t t) { (void)t; }
static inline void vTaskDelay(TickType_t t) { (void)t; }
static inline TaskHandle_t xTaskGetCurrentTaskHandle(void) { return 0; }
static inline TickType_t xTaskGetTickCount(void) { return 0; }
static inline void vTaskSuspend(TaskHandle_t t) { (void)t; }
static inline void vTaskResume(TaskHandle_t t) { (void)t; }

typedef void (*TaskFunction_t)(void *);
static inline void vTaskDelayUntil(TickType_t* t, TickType_t inc){(void)t;(void)inc;}
