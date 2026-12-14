#pragma once
#include <stddef.h>
#include "esp_err.h"
#define UART_NUM_0 0
#define UART_NUM_1 1
#define UART_NUM_2 2
#define UART_PIN_NO_CHANGE (-1)
typedef int uart_port_t;
typedef int uart_mode_t;
#define UART_MODE_RS485_HALF_DUPLEX 1
typedef struct { int baud_rate; int data_bits; int parity; int stop_bits; int flow_ctrl; int source_clk; } uart_config_t;
static inline int uart_write_bytes(int p,const void* d,size_t n){(void)p;(void)d;return (int)n;}
static inline int uart_read_bytes(int p,void* d,size_t n,int t){(void)p;(void)d;(void)n;(void)t;return 0;}
static inline esp_err_t uart_param_config(int p,const uart_config_t* c){(void)p;(void)c;return 0;}
static inline esp_err_t uart_set_pin(int a,int b,int c,int d,int e){(void)a;(void)b;(void)c;(void)d;(void)e;return 0;}
static inline esp_err_t uart_driver_install(int a,int b,int c,int d,void* e,int f){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;return 0;}
static inline esp_err_t uart_driver_delete(int p){(void)p;return 0;}
static inline int uart_is_driver_installed(int p){(void)p;return 0;}
static inline esp_err_t uart_set_mode(int p,int m){(void)p;(void)m;return 0;}
static inline esp_err_t uart_set_rx_timeout(int p,int t){(void)p;(void)t;return 0;}
#include <stddef.h>

#define UART_DATA_8_BITS 3
#define UART_PARITY_DISABLE 0
#define UART_STOP_BITS_1 1
#define UART_HW_FLOWCTRL_DISABLE 0
#define UART_DATA 1
#define UART_FIFO_OVF 2
#define UART_BUFFER_FULL 3
#define UART_FRAME_ERR 4
#define UART_PARITY_ERR 5
typedef struct { int type; int size; } uart_event_t;
