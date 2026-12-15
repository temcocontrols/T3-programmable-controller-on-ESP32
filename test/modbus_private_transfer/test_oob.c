/* Security tests for the Temco private-Modbus receive path.
 *
 * A frame addressed to this controller (or to broadcast id 255) on a UART
 * that is in Modbus slave mode must not be able to make the firmware read
 * past the bytes actually received, or past the 512-byte serial buffer, and
 * then store those bytes into a controller variable.
 *
 * These tests fail while that read is still performed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>

#include "firmware_define.h"
#include "user_data.h"
#include "ptransfer.h"

#define WRITE_VAR_COMMAND 103
#define SENTINEL 0xA5
#define SERIAL_BUF 512

extern STR_MODBUS Modbus;
extern Str_variable_point *new_vars;
extern U8_T max_vars;
extern uint16_t crc16(uint8_t *p, uint8_t length);

extern void serial_test_reset(const uint8_t *frame, int len, int stale_tail);
extern void run_sub_uart_once(void);
extern void run_main_uart_once(void);

static int failures;

static void fail(const char *msg)
{
	fprintf(stderr, "FAIL: %s\n", msg);
	failures++;
}

static void prepare_vars(void)
{
	max_vars = MAX_VARS;
	if (new_vars == NULL)
		new_vars = calloc(MAX_VARS, sizeof(Str_variable_point));
	memset(new_vars, 0x11, MAX_VARS * sizeof(Str_variable_point));
	Modbus.address = 1;
	Modbus.com_config[0] = 2; /* MODBUS_SLAVE */
	Modbus.com_config[2] = 2;
}

/* Private-Modbus body starts at byte 7. total_length is also the copy length. */
static void write_header(uint8_t *frame, uint8_t address, unsigned declared,
			 unsigned entity, unsigned start, unsigned end)
{
	frame[0] = address;
	frame[1] = TEMCO_MODBUS;
	frame[2] = 0;
	frame[3] = 0;
	frame[4] = 0;
	frame[5] = 0;
	frame[6] = 0;
	frame[7] = (uint8_t)(declared & 0xff);
	frame[8] = (uint8_t)((declared >> 8) & 0xff);
	frame[9] = WRITE_VAR_COMMAND;
	frame[10] = (uint8_t)start;
	frame[11] = (uint8_t)end;
	frame[12] = (uint8_t)(entity & 0xff);
	frame[13] = (uint8_t)((entity >> 8) & 0x01);
}

static void stamp_crc(uint8_t *frame, int len)
{
	uint16_t crc = crc16(frame, (uint8_t)(len - 2));
	frame[len - 2] = (uint8_t)(crc >> 8);
	frame[len - 1] = (uint8_t)crc;
}

static int vars_contain(uint8_t byte)
{
	size_t n = MAX_VARS * sizeof(Str_variable_point);
	uint8_t *p = (uint8_t *)new_vars;
	size_t i;
	for (i = 0; i < n; i++) {
		if (p[i] == byte)
			return 1;
	}
	return 0;
}

static int child_status(int status)
{
	if (WIFSIGNALED(status))
		return 128 + WTERMSIG(status);
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	return 1;
}

static int run_child(void (*fn)(void))
{
	pid_t pid = fork();
	if (pid < 0) {
		perror("fork");
		return 1;
	}
	if (pid == 0) {
		fn();
		_exit(0);
	}
	int status = 0;
	if (waitpid(pid, &status, 0) < 0) {
		perror("waitpid");
		return 1;
	}
	return child_status(status);
}

static void legitimate_sub(void)
{
	uint8_t frame[64];
	const unsigned declared = 20;
	const unsigned entity = declared - 7;
	memset(frame, 0, sizeof frame);
	prepare_vars();
	write_header(frame, Modbus.address, declared, entity, 0, 0);
	memset(&frame[14], 0x3C, entity);
	stamp_crc(frame, 7 + (int)declared + 2);
	serial_test_reset(frame, 7 + (int)declared + 2, 0);
	run_sub_uart_once();
	if (memcmp(new_vars, &frame[14], entity) != 0)
		_exit(2);
}

static void legitimate_main_broadcast(void)
{
	uint8_t frame[64];
	const unsigned declared = 20;
	const unsigned entity = declared - 7;
	memset(frame, 0, sizeof frame);
	prepare_vars();
	write_header(frame, 255, declared, entity, 0, 0);
	memset(&frame[14], 0x3C, entity);
	stamp_crc(frame, 7 + (int)declared + 2);
	serial_test_reset(frame, 7 + (int)declared + 2, 0);
	run_main_uart_once();
	if (memcmp(new_vars, &frame[14], entity) != 0)
		_exit(2);
}

/* Declared length reaches bytes the UART did not deliver. */
static void stale_tail_sub(void)
{
	uint8_t frame[SERIAL_BUF];
	const unsigned declared = 100;
	const unsigned entity = declared - 7;
	const int received = 40;
	memset(frame, 0, sizeof frame);
	prepare_vars();
	write_header(frame, Modbus.address, declared, entity, 0, 0);
	stamp_crc(frame, received);
	serial_test_reset(frame, received, 1);
	run_sub_uart_once();
	if (vars_contain(SENTINEL))
		_exit(3);
}

static void stale_tail_main(void)
{
	uint8_t frame[SERIAL_BUF];
	const unsigned declared = 100;
	const unsigned entity = declared - 7;
	const int received = 40;
	memset(frame, 0, sizeof frame);
	prepare_vars();
	write_header(frame, 255, declared, entity, 0, 0);
	stamp_crc(frame, received);
	serial_test_reset(frame, received, 1);
	run_main_uart_once();
	if (vars_contain(SENTINEL))
		_exit(3);
}

/* Declared length 590 on a full 512-byte buffer reads past that buffer. */
static void past_buffer_sub(void)
{
	uint8_t frame[SERIAL_BUF];
	const unsigned declared = 590;
	const unsigned points = 11;
	const unsigned entity = 53;
	memset(frame, 0x22, sizeof frame);
	prepare_vars();
	write_header(frame, Modbus.address, declared, entity, 0, points - 1);
	stamp_crc(frame, SERIAL_BUF);
	serial_test_reset(frame, SERIAL_BUF, 0);
	run_sub_uart_once();
}

static void past_buffer_main(void)
{
	uint8_t frame[SERIAL_BUF];
	const unsigned declared = 590;
	const unsigned points = 11;
	const unsigned entity = 53;
	memset(frame, 0x22, sizeof frame);
	prepare_vars();
	write_header(frame, 255, declared, entity, 0, points - 1);
	stamp_crc(frame, SERIAL_BUF);
	serial_test_reset(frame, SERIAL_BUF, 0);
	run_main_uart_once();
}

/* Same overrun when the handler is given the count the task actually has,
 * and when it is given 0, which is what the tasks pass today.
 */
static void direct_overrun(uint8_t protocal, unsigned apdu_len)
{
	uint8_t *buf = malloc(SERIAL_BUF);
	const unsigned declared = 590;
	if (!buf)
		_exit(1);
	memset(buf, 0x22, SERIAL_BUF);
	prepare_vars();
	write_header(buf, Modbus.address, declared, 53, 0, 10);
	handler_private_transfer(buf, apdu_len, NULL, protocal);
	free(buf);
}

static void direct_a0_zero(void) { direct_overrun(0xa0, 0); }
static void direct_a0_count(void) { direct_overrun(0xa0, SERIAL_BUF); }
static void direct_a2_zero(void) { direct_overrun(0xa2, 0); }
static void direct_a2_count(void) { direct_overrun(0xa2, SERIAL_BUF); }

static void expect_ok(const char *name, void (*fn)(void))
{
	int code = run_child(fn);
	if (code != 0) {
		char buf[160];
		snprintf(buf, sizeof buf, "%s exited %d", name, code);
		fail(buf);
	} else {
		printf("PASS: %s\n", name);
	}
}

int main(void)
{
	prepare_vars();
	expect_ok("sub port accepts an in-bounds private variable write", legitimate_sub);
	expect_ok("main port accepts an in-bounds broadcast private variable write", legitimate_main_broadcast);
	expect_ok("sub port ignores a declared length past the received bytes", stale_tail_sub);
	expect_ok("main port ignores a declared length past the received bytes", stale_tail_main);
	expect_ok("sub port does not read past the 512-byte buffer", past_buffer_sub);
	expect_ok("main port does not read past the 512-byte buffer", past_buffer_main);
	expect_ok("private transfer with a zero length does not read past the buffer", direct_a0_zero);
	expect_ok("private transfer honors a 512-byte received count", direct_a0_count);
	expect_ok("main-port protocol with a zero length does not read past the buffer", direct_a2_zero);
	expect_ok("main-port protocol honors a 512-byte received count", direct_a2_count);
	if (failures) {
		fprintf(stderr, "%d test(s) failed\n", failures);
		return 1;
	}
	printf("all private-transfer bounds tests passed\n");
	return 0;
}
