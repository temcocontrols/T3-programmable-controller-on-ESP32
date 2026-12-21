#ifndef ESP_TIMER_H
#define ESP_TIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int64_t esp_timer_get_time(void);

typedef struct esp_timer *esp_timer_handle_t;
typedef void (*esp_timer_cb_t)(void *arg);
typedef struct {
    esp_timer_cb_t callback;
    void *arg;
    const char *name;
} esp_timer_create_args_t;

int esp_timer_create(const esp_timer_create_args_t *create_args, esp_timer_handle_t *out_handle);
int esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period_us);

#ifdef __cplusplus
}
#endif

#endif // ESP_TIMER_H
