#pragma once
#include <stddef.h>
int uart_write_bytes(int uart_num, const char *src, size_t size);
#define UART_NUM_0 0
