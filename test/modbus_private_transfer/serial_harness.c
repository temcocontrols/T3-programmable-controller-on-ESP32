/* Host stand-in for the UART driver only.
 * uart_read_bytes copies the bytes the driver would copy and returns that
 * count. It does not erase the rest of the caller buffer (driver/uart.c).
 * The tasks, CRC, checkdata, and put_io_buf below are the firmware sources.
 */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "firmware_define.h"
#include "user_data.h"
#include "ptransfer.h"
#include "esp_log.h"

extern U32_T com_rx[3];

#define MULTIPLE_WRITE_VARIABLES 0x10

typedef void *QueueHandle_t;
typedef int BaseType_t;
typedef uint32_t TickType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#ifndef portTICK_PERIOD_MS
#define portTICK_PERIOD_MS 1
#endif

typedef enum {
	UART_DATA,
	UART_BREAK,
	UART_BUFFER_FULL,
	UART_FIFO_OVF,
	UART_FRAME_ERR,
	UART_PARITY_ERR,
	UART_DATA_BREAK,
	UART_PATTERN_DET,
	UART_EVENT_MAX
} uart_event_type_t;

typedef struct {
	uart_event_type_t type;
	size_t size;
	bool timeout_flag;
} uart_event_t;

STR_MODBUS Modbus;
STR_Task_Test task_test;
uint8_t count_modbus_slave[3];
uint8_t led_sub_rx, led_sub_tx, led_main_rx, led_main_tx;
uint8_t flagLED_sub_rx, flagLED_sub_tx, flagLED_main_rx, flagLED_main_tx;
uint8_t flagLED_ether_tx, flagLED_ether_rx;
uint32_t system_timer;
uint16_t Test[50];
uint8_t modbus_send_buf[500];
uint16_t modbus_send_len;
const int uart_num_sub = 0;
const int uart_num_main = 2;
#define UART_NUM_2 2
U8_T CRChi = 0xff;
U8_T CRClo = 0xff;

static QueueHandle_t uart0_queue;
static jmp_buf serial_done;
static const uint8_t *injected_frame;
static int injected_len;
static int fill_unread_tail;
static int read_calls;
static int queue_calls;

static void setup_reg_data(void) {}
void vTaskDelay(TickType_t ticks) { (void)ticks; }

BaseType_t xQueueReceive(QueueHandle_t queue, void *event, TickType_t wait)
{
	uart_event_t *out = event;
	(void)queue;
	(void)wait;
	if (queue_calls++ == 0) {
		memset(out, 0, sizeof(*out));
		out->type = UART_DATA;
		out->size = (size_t)injected_len;
		return pdTRUE;
	}
	longjmp(serial_done, 1);
}

BaseType_t xQueuePeek(QueueHandle_t queue, void *event, TickType_t wait)
{
	(void)queue;
	(void)event;
	(void)wait;
	return pdFALSE;
}

int uart_read_bytes(int uart_num, void *buf, uint32_t length, TickType_t ticks)
{
	uint8_t *dst = buf;
	int n = injected_len;
	(void)uart_num;
	(void)ticks;
	if (read_calls++ > 0)
		longjmp(serial_done, 1);
	if (n > (int)length)
		n = (int)length;
	if (n > 0)
		memcpy(dst, injected_frame, (size_t)n);
	/* Bytes the driver did not receive stay in the caller buffer. */
	if (fill_unread_tail && n < (int)length)
		memset(dst + n, 0xA5, (size_t)length - (size_t)n);
	return n;
}

#include "generated_crc_checkdata.c"
#include "generated_uart_tasks.c"

void serial_test_reset(const uint8_t *frame, int len, int stale_tail)
{
	injected_frame = frame;
	injected_len = len;
	fill_unread_tail = stale_tail;
	read_calls = 0;
	queue_calls = 0;
	uart0_queue = (QueueHandle_t)1;
}

void run_sub_uart_once(void)
{
	if (setjmp(serial_done) == 0)
		uart0_rx_task(NULL);
}

void run_main_uart_once(void)
{
	if (setjmp(serial_done) == 0)
		uart2_rx_task(NULL);
}

/* Real destination selector, compiled from user_data.c. */
#include "generated_put_io_buf.c"
