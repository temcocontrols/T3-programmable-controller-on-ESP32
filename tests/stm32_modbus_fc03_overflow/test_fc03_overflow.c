/*
 * Host execution of the sensor-board Modbus slave.
 *
 * The UART ISR, CRC check, and function 3 response builder are the firmware
 * sources. The comm-task slice below is the body of vCOMMTask: one decrement
 * of dealwithTag, then dealwithData when it reaches 1. Bytes are injected
 * through USART1_IRQHandler the same way a received octet is.
 *
 * A quantity whose encoded reply cannot fit in uart_send must not store past
 * that array and must not stick the comm task inside the builder. A normal
 * function 3 or 6 exchange must still complete.
 */

#include "modbus.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void USART1_IRQHandler(void);

extern u16 test[300];
extern vu8 transmit_finished;
extern vu8 rece_size;
extern u16 sendbyte_num;
extern u8 tx_count;

USART_TypeDef usart1_instance;
volatile unsigned long host_pa_out[16];

static uint8_t rx_byte;
static int rx_pending;
static int tx_enabled;
static uint8_t transmitted[600];
static int transmitted_len;

uint16_t USART_ReceiveData(USART_TypeDef *usart)
{
	(void)usart;
	return rx_byte;
}

uint16_t USART_GetITStatus(USART_TypeDef *usart, uint16_t interrupt)
{
	(void)usart;
	if (interrupt == USART_IT_RXNE && rx_pending) {
		rx_pending = 0;
		return SET;
	}
	if (interrupt == USART_IT_TXE && tx_enabled)
		return SET;
	return RESET;
}

void USART_ITConfig(USART_TypeDef *usart, uint16_t interrupt, uint16_t state)
{
	(void)usart;
	if (interrupt == USART_IT_TXE)
		tx_enabled = (state == ENABLE);
}

void USART_SendData(USART_TypeDef *usart, uint16_t data)
{
	(void)usart;
	if (transmitted_len < (int)sizeof transmitted)
		transmitted[transmitted_len++] = (uint8_t)data;
}

void USART_ClearFlag(USART_TypeDef *usart, uint16_t flag)
{
	(void)usart;
	(void)flag;
}

static void fail(const char *message)
{
	fprintf(stderr, "FAIL: %s\n", message);
	fflush(stderr);
	exit(1);
}

static void append_crc(uint8_t *frame, int payload_len)
{
	u16 crc = crc16(frame, (u8)payload_len);
	frame[payload_len] = (uint8_t)(crc >> 8);
	frame[payload_len + 1] = (uint8_t)crc;
}

static void drain_transmitter(void)
{
	int spins = 0;
	while (tx_enabled && spins < 600) {
		USART1_IRQHandler();
		spins++;
	}
}

/* vCOMMTask's per-tick body, STM32/Multimeter/USER/main.c. */
static void comm_task_slice(void)
{
	if (dealwithTag) {
		dealwithTag--;
		if (dealwithTag == 1)
			dealwithData();
	}
	if (serial_receive_timeout_count > 0) {
		serial_receive_timeout_count--;
		if (serial_receive_timeout_count == 0)
			serial_restart();
	}
}

static void reset_slave(void)
{
	memset(test, 0, sizeof test);
	memset(uart_send, 0, USART_SEND_LEN);
	transmit_finished = 0;
	tx_enabled = 0;
	transmitted_len = 0;
	rx_pending = 0;
	modbus_init();
}

static void feed_frame(const uint8_t *frame, int length)
{
	int i;
	for (i = 0; i < length; i++) {
		rx_byte = frame[i];
		rx_pending = 1;
		USART1_IRQHandler();
	}
}

static void exchange(uint8_t *frame, int payload_len)
{
	append_crc(frame, payload_len);
	feed_frame(frame, payload_len + 2);
	comm_task_slice();
	drain_transmitter();
}

static void on_alarm(int signo)
{
	(void)signo;
	fail("function 3 handler did not return to the comm task");
}

static int adjacent_state(void)
{
	uint8_t *base = uart_send + USART_SEND_LEN;
	return (uint8_t *)&transmit_finished == base &&
		(uint8_t *)&revce_count == base + 1 &&
		(uint8_t *)&rece_size == base + 2;
}

static void require_adjacent_state(void)
{
	if (!adjacent_state()) {
		fprintf(stderr,
			"layout: uart_send %p transmit_finished %p revce_count %p rece_size %p\n",
			(void *)uart_send, (void *)&transmit_finished,
			(void *)&revce_count, (void *)&rece_size);
		fail("receive-state globals are not the bytes immediately after uart_send");
	}
}

/*
 * After a request is parsed, the builder may reject it (serial_restart clears
 * the receive counter) or accept it. It must not store through the end of
 * uart_send into the following globals, and the length it hands to the
 * transmitter must fit in that array.
 */
static volatile int watch_state;
static volatile int state_smashed;
static uint8_t snap_finished;
static uint8_t snap_revce;
static uint8_t snap_rece;

static int state_was_smashed(uint8_t finished, uint8_t revce, uint8_t rece)
{
	if (finished != snap_finished || rece != snap_rece)
		return 1;
	if (revce != snap_revce && revce != 0)
		return 1;
	return 0;
}

static void *watch_receive_state(void *unused)
{
	(void)unused;
	while (watch_state) {
		uint8_t finished = transmit_finished;
		uint8_t revce = revce_count;
		uint8_t rece = rece_size;
		if (state_was_smashed(finished, revce, rece)) {
			fprintf(stderr,
				"overflow stored past uart_send: transmit_finished=%u revce_count=%u rece_size=%u (were %u %u %u)\n",
				finished, revce, rece, snap_finished, snap_revce, snap_rece);
			fflush(stderr);
			state_smashed = 1;
			watch_state = 0;
			return NULL;
		}
	}
	return NULL;
}

static void assert_receive_state_intact(uint8_t revce_before, uint8_t rece_before,
	uint8_t finished_before)
{
	if (transmit_finished != finished_before ||
		rece_size != rece_before ||
		(revce_count != revce_before && revce_count != 0)) {
		fprintf(stderr,
			"state after reply: transmit_finished=%u revce_count=%u rece_size=%u sendbyte_num=%u (were %u %u %u)\n",
			transmit_finished, revce_count, rece_size, sendbyte_num,
			finished_before, revce_before, rece_before);
		fail("response builder wrote the globals that follow uart_send");
	}
	if (sendbyte_num > USART_SEND_LEN)
		fail("transmitter was armed with a length past uart_send");
}

static void build_read(uint8_t *frame, uint8_t station, uint16_t address, uint16_t quantity)
{
	frame[0] = station;
	frame[1] = READ_VARIABLES;
	frame[2] = (uint8_t)(address >> 8);
	frame[3] = (uint8_t)address;
	frame[4] = (uint8_t)(quantity >> 8);
	frame[5] = (uint8_t)quantity;
}

static void build_write(uint8_t *frame, uint8_t station, uint16_t address, uint16_t value)
{
	frame[0] = station;
	frame[1] = WRITE_VARIABLES;
	frame[2] = (uint8_t)(address >> 8);
	frame[3] = (uint8_t)address;
	frame[4] = (uint8_t)(value >> 8);
	frame[5] = (uint8_t)value;
}

static void write_register(uint8_t station, uint16_t address, uint16_t value)
{
	uint8_t frame[8];
	build_write(frame, station, address, value);
	exchange(frame, 6);
	serial_restart();
	tx_enabled = 0;
	transmitted_len = 0;
}

static void read_quantity(uint8_t station, uint16_t address, uint16_t quantity)
{
	uint8_t frame[8];
	uint8_t revce_before;
	uint8_t rece_before;
	uint8_t finished_before;

	build_read(frame, station, address, quantity);
	append_crc(frame, 6);
	feed_frame(frame, 8);
	if (revce_count != 8 || rece_size != 8 || dealwithTag != 2)
		fail("function 3 frame was not accepted by the receive ISR");

	revce_before = revce_count;
	rece_before = rece_size;
	finished_before = transmit_finished;
	snap_finished = finished_before;
	snap_revce = revce_before;
	snap_rece = rece_before;
	state_smashed = 0;
	watch_state = 1;
	{
		pthread_t watcher;
		if (pthread_create(&watcher, NULL, watch_receive_state, NULL) != 0)
			fail("could not watch the globals after uart_send");
		signal(SIGALRM, on_alarm);
		alarm(2);
		comm_task_slice();
		alarm(0);
		watch_state = 0;
		pthread_join(watcher, NULL);
	}
	if (state_smashed)
		fail("response builder wrote the globals that follow uart_send");
	assert_receive_state_intact(revce_before, rece_before, finished_before);
}

static void test_layout(void)
{
	require_adjacent_state();
	printf("layout: transmit_finished, revce_count, rece_size follow uart_send\n");
}

static void test_in_range_read_returns_written_register(void)
{
	uint8_t frame[8];

	reset_slave();
	write_register(254, 8, 0x1234);
	build_read(frame, 254, 8, 1);
	exchange(frame, 6);

	if (transmitted_len < 5)
		fail("in-range function 3 produced no response");
	if (transmitted[0] != 254 || transmitted[1] != READ_VARIABLES || transmitted[2] != 2)
		fail("in-range function 3 header was not a one-register reply");
	if (transmitted[3] != 0x12 || transmitted[4] != 0x34)
		fail("in-range function 3 did not return the holding register just written");
	if (sendbyte_num > USART_SEND_LEN)
		fail("in-range reply armed the transmitter past uart_send");
	printf("in-range function 3 returned the written register\n");
}

static void test_modbus_max_quantity_stays_in_buffer(void)
{
	reset_slave();
	read_quantity(254, 0, 125);
	if (sendbyte_num == 0)
		fail("quantity 125 was dropped; a fitting legal read must still be answered");
	if (uart_send[2] != (uint8_t)(125u * 2u))
		fail("quantity 125 reply byte count does not match one register per value");
	printf("quantity 125 stayed inside uart_send\n");
}

static void test_bad_crc_does_not_build_a_reply(void)
{
	uint8_t frame[8];
	uint8_t finished_before;

	reset_slave();
	build_read(frame, 254, 0, 255);
	frame[6] = 0x00;
	frame[7] = 0x00;
	feed_frame(frame, 8);
	finished_before = transmit_finished;
	comm_task_slice();
	if (transmit_finished != finished_before)
		fail("rejected frame overwrote transmit_finished");
	if (rece_size != 8)
		fail("rejected frame overwrote rece_size");
	if (tx_enabled)
		fail("rejected frame armed the transmitter");
	printf("bad CRC did not build a reply\n");
}

static void test_overflow_quantity(uint8_t station, uint16_t quantity, const char *name)
{
	reset_slave();
	/* Chosen payload so a CRC byte that spills out of the buffer is not zero. */
	write_register(station, 0, 0xA55A);
	write_register(station, 1, 0x5AA5);
	read_quantity(station, 0, quantity);
	printf("%s did not write past uart_send\n", name);
}

int main(int argc, char **argv)
{
	const char *mode;

	if (argc != 2) {
		fprintf(stderr, "usage: %s layout|in-range|max-fit|bad-crc|overflow-254|overflow-255|overflow-high|overflow-id0|overflow-id255\n", argv[0]);
		return 2;
	}
	mode = argv[1];
	if (strcmp(mode, "layout") == 0)
		test_layout();
	else if (strcmp(mode, "in-range") == 0)
		test_in_range_read_returns_written_register();
	else if (strcmp(mode, "max-fit") == 0)
		test_modbus_max_quantity_stays_in_buffer();
	else if (strcmp(mode, "bad-crc") == 0)
		test_bad_crc_does_not_build_a_reply();
	else if (strcmp(mode, "overflow-254") == 0)
		test_overflow_quantity(254, 254, "quantity 254");
	else if (strcmp(mode, "overflow-255") == 0)
		test_overflow_quantity(254, 255, "quantity 255");
	else if (strcmp(mode, "overflow-high") == 0)
		test_overflow_quantity(254, 0x01FE, "quantity with high byte set");
	else if (strcmp(mode, "overflow-id0") == 0)
		test_overflow_quantity(0, 254, "station 0 quantity 254");
	else if (strcmp(mode, "overflow-id255") == 0)
		test_overflow_quantity(255, 255, "station 255 quantity 255");
	else {
		fprintf(stderr, "unknown mode %s\n", mode);
		return 2;
	}
	return 0;
}
