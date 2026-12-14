#pragma once
#include "esp_err.h"
#define I2C_NUM_0 0
#define I2C_NUM_1 1
typedef int i2c_port_t;
static inline esp_err_t i2c_set_timeout(int p,int t){(void)p;(void)t;return 0;}
