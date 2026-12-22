#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define UART_NUM_0 0
#define UART_NUM_1 1
#define UART_NUM_2 2
#define UART_PIN_NO_CHANGE (-1)
#define UART_DATA_8_BITS 3
#define UART_PARITY_DISABLE 0
#define UART_STOP_BITS_1 1
#define UART_HW_FLOWCTRL_DISABLE 0
#define UART_SCLK_DEFAULT 0
#define UART_MODE_UART 0
#define UART_MODE_RS485_HALF_DUPLEX 1

typedef enum {
    UART_DATA = 0,
    UART_BREAK = 1,
    UART_BUFFER_FULL = 2,
    UART_FIFO_OVF = 3,
    UART_FRAME_ERR = 4,
    UART_PARITY_ERR = 5,
    UART_DATA_BREAK = 6,
    UART_EVENT_MAX
} uart_event_type_t;

typedef struct {
    uart_event_type_t type;
    size_t size;
    bool timeout_flag;
} uart_event_t;

typedef struct {
    int baud_rate;
    int data_bits;
    int parity;
    int stop_bits;
    int flow_ctrl;
    int source_clk;
} uart_config_t;

int uart_write_bytes(int port, const void *data, size_t len);
int uart_read_bytes(int port, void *data, size_t len, TickType_t timeout);
int uart_is_driver_installed(int port);
int uart_driver_delete(int port);
int uart_param_config(int port, const uart_config_t *config);
int uart_set_pin(int port, int tx, int rx, int rts, int cts);
int uart_driver_install(int port, int rx_buf, int tx_buf, int queue_size, void *queue, int intr_flags);
int uart_set_mode(int port, int mode);
int uart_set_rx_timeout(int port, int timeout);
int uart_flush_input(int port);
