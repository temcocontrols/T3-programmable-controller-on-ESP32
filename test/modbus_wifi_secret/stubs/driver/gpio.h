#pragma once
#include <stdint.h>
#define GPIO_NUM_0 0
#define GPIO_NUM_1 1
#define GPIO_NUM_2 2
#define GPIO_NUM_3 3
#define GPIO_NUM_12 12
#define GPIO_NUM_13 13
#define GPIO_NUM_15 15
#define GPIO_NUM_32 32
#define GPIO_NUM_MAX 40
typedef struct {
    uint64_t pin_bit_mask;
    int mode;
    int pull_up_en;
    int pull_down_en;
    int intr_type;
} gpio_config_t;
#define GPIO_MODE_OUTPUT 1
#define GPIO_INTR_DISABLE 0
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLDOWN_DISABLE 0
static inline int gpio_config(const gpio_config_t *c) { (void)c; return 0; }
static inline int gpio_set_level(int pin, int level) { (void)pin; (void)level; return 0; }
