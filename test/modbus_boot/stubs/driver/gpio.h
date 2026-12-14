#pragma once
#include <stdint.h>
#include "esp_err.h"
typedef int gpio_num_t;
typedef int gpio_int_type_t;
typedef int gpio_mode_t;
typedef int gpio_pull_mode_t;
#define GPIO_NUM_0 0
#define GPIO_NUM_1 1
#define GPIO_NUM_2 2
#define GPIO_NUM_3 3
#define GPIO_NUM_12 12
#define GPIO_NUM_13 13
#define GPIO_NUM_15 15
#define GPIO_NUM_32 32
#define GPIO_INTR_DISABLE 0
#define GPIO_MODE_OUTPUT 1
#define GPIO_MODE_INPUT 2
typedef struct {
    uint64_t pin_bit_mask;
    gpio_int_type_t intr_type;
    gpio_mode_t mode;
    int pull_up_en;
    int pull_down_en;
} gpio_config_t;
static inline esp_err_t gpio_config(const gpio_config_t* c){(void)c;return 0;}
static inline esp_err_t gpio_set_level(int p,int l){(void)p;(void)l;return 0;}
static inline int gpio_get_level(int p){(void)p;return 0;}
