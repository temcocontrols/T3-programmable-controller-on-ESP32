#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

enum { UART_NUM_0 = 0, UART_NUM_2 = 2 };
enum {
    UART_DATA_8_BITS = 3,
    UART_PARITY_DISABLE = 0,
    UART_STOP_BITS_1 = 1,
    UART_HW_FLOWCTRL_DISABLE = 0,
    UART_PIN_NO_CHANGE = -1,
    UART_MODE_RS485_HALF_DUPLEX = 1,
};

typedef struct {
    int baud_rate;
    int data_bits;
    int parity;
    int stop_bits;
    int flow_ctrl;
    int source_clk;
} uart_config_t;

typedef enum {
    UART_DATA = 0,
    UART_FIFO_OVF,
    UART_BUFFER_FULL,
    UART_FRAME_ERR,
    UART_PARITY_ERR,
} uart_event_type_t;

typedef struct {
    uart_event_type_t type;
    size_t size;
} uart_event_t;

esp_err_t uart_flush_input(int uart_num);

int uart_write_bytes(int uart_num, const char *src, size_t size);
bool uart_is_driver_installed(int uart_num);
esp_err_t uart_driver_delete(int uart_num);
esp_err_t uart_param_config(int uart_num, const uart_config_t *cfg);
esp_err_t uart_set_pin(int uart_num, int tx, int rx, int rts, int cts);
esp_err_t uart_driver_install(int uart_num, int rx_buf, int tx_buf, int queue_size, QueueHandle_t *queue, int intr_flags);
esp_err_t uart_set_mode(int uart_num, int mode);
esp_err_t uart_set_rx_timeout(int uart_num, uint8_t timeout);
int uart_read_bytes(int uart_num, void *buf, size_t length, TickType_t ticks);
