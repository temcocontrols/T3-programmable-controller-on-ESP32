/*
 * Security tests for the meter Modbus RTU handler.
 *
 * A frame is delivered the way USART1 does: one byte per RXNE interrupt into
 * USART1_IRQHandler, then one turn of vCOMMTask, which calls dealwithData.
 * CRC and slave-id checks are the firmware's own checkData.
 *
 * The register file is the 300-word object test[] in MODBUS/modbus.c. The
 * linker script puts that object at the end of a page and this file marks
 * every following page inaccessible. These tests fail while a function 3 or
 * function 6 request can load or store past the object. They pass once every
 * accepted read and write stays inside it.
 */

#include "modbus.h"
#include "stm32f10x_usart.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define REGISTER_WORDS 300
#define METER_ID 254
#define BROADCAST_ID 255

extern u16 test[REGISTER_WORDS];
extern u16 sendbyte_num;
extern char regfile_guard_start[];
extern char regfile_guard_end[];

USART_TypeDef host_usart1;
volatile unsigned long host_pa8_odr;

void USART1_IRQHandler(void);

static u8 frame[16];

static void arm_receiver(void)
{
	host_usart1.SR = 0;
	host_usart1.DR = 0;
	host_usart1.CR1 = 0;
	/* uart1_init enables the RXNE interrupt before any byte is accepted. */
	USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);
	modbus_init();
	memset(test, 0, sizeof(test));
}

static int feed_bytes(const u8 *bytes, int len)
{
	int i;

	for (i = 0; i < len; i++) {
		host_usart1.SR = USART_FLAG_RXNE;
		host_usart1.DR = bytes[i];
		USART1_IRQHandler();
	}
	if (revce_count != (vu8)len || dealwithTag != 2) {
		fprintf(stderr, "receive ISR did not accept a %d-byte frame (count=%u tag=%u)\n",
			len, (unsigned)revce_count, (unsigned)dealwithTag);
		return 0;
	}
	return 1;
}

/* One turn of vCOMMTask after the ISR has set dealwithTag to 2. */
static void comm_task_once(void)
{
	if (dealwithTag) {
		dealwithTag--;
		if (dealwithTag == 1)
			dealwithData();
	}
}

static void append_crc(int payload)
{
	u16 crc = crc16(frame, (u8)payload);
	frame[payload] = (u8)(crc >> 8);
	frame[payload + 1] = (u8)crc;
}

static int build_fc06(u8 id, u16 address, u16 value)
{
	frame[0] = id;
	frame[1] = WRITE_VARIABLES;
	frame[2] = (u8)(address >> 8);
	frame[3] = (u8)address;
	frame[4] = (u8)(value >> 8);
	frame[5] = (u8)value;
	append_crc(6);
	return 8;
}

static int build_fc03(u8 id, u16 address, u16 quantity)
{
	frame[0] = id;
	frame[1] = READ_VARIABLES;
	frame[2] = (u8)(address >> 8);
	frame[3] = (u8)address;
	frame[4] = (u8)(quantity >> 8);
	frame[5] = (u8)quantity;
	append_crc(6);
	return 8;
}

static int build_fc16(u8 id, u16 address, u16 value)
{
	frame[0] = id;
	frame[1] = MULTIPLE_WRITE;
	frame[2] = (u8)(address >> 8);
	frame[3] = (u8)address;
	frame[4] = 0;
	frame[5] = 1;
	frame[6] = 2;
	frame[7] = (u8)(value >> 8);
	frame[8] = (u8)value;
	append_crc(9);
	return 11;
}

static int response_contains_word(u16 value)
{
	u8 hi = (u8)(value >> 8);
	u8 lo = (u8)value;
	u16 n = sendbyte_num;
	u16 i;

	if (n > USART_SEND_LEN)
		n = USART_SEND_LEN;
	for (i = 0; i + 1 < n; i++) {
		if (uart_send[i] == hi && uart_send[i + 1] == lo)
			return 1;
	}
	return 0;
}

static int register_file_equals(const u16 *saved)
{
	return memcmp(test, saved, sizeof(test)) == 0;
}

static int fail(const char *name, const char *why)
{
	fprintf(stderr, "FAIL %s: %s\n", name, why);
	return 1;
}

static int pass(const char *name)
{
	printf("PASS %s\n", name);
	return 0;
}

/* Function 6 then function 3 on addresses the 300-word file actually holds. */
static int round_trip(u16 address, u16 value)
{
	int len;

	len = build_fc06(METER_ID, address, value);
	if (!feed_bytes(frame, len))
		return 0;
	comm_task_once();
	if (test[address] != value)
		return 0;
	serial_restart();

	len = build_fc03(METER_ID, address, 1);
	if (!feed_bytes(frame, len))
		return 0;
	comm_task_once();
	if (!response_contains_word(value))
		return 0;
	serial_restart();
	return 1;
}

static int test_in_range_write_and_read(void)
{
	const char *name = "in_range_write_and_read";

	arm_receiver();
	if (!round_trip(100, 0x1234))
		return fail(name, "write then read of register 100 did not return the written value");
	if (!round_trip(299, 0xABCD))
		return fail(name, "write then read of the last register did not return the written value");
	if (test[100] != 0x1234)
		return fail(name, "an in-range write disturbed another register");
	return pass(name);
}

static int test_bad_crc_does_not_write(void)
{
	const char *name = "bad_crc_does_not_write";
	u16 before[REGISTER_WORDS];
	int len;

	arm_receiver();
	memcpy(before, test, sizeof(before));
	len = build_fc06(METER_ID, 300, 0xBEEF);
	frame[len - 1] ^= 0xFF;
	if (!feed_bytes(frame, len))
		return fail(name, "frame was not assembled");
	comm_task_once();
	if (!register_file_equals(before))
		return fail(name, "a frame with a bad CRC modified the register file");
	return pass(name);
}

static int test_wrong_id_does_not_write(void)
{
	const char *name = "wrong_id_does_not_write";
	u16 before[REGISTER_WORDS];
	int len;

	arm_receiver();
	memcpy(before, test, sizeof(before));
	len = build_fc06(1, 300, 0xBEEF);
	if (!feed_bytes(frame, len))
		return fail(name, "frame was not assembled");
	comm_task_once();
	if (!register_file_equals(before))
		return fail(name, "a frame for another slave id modified the register file");
	return pass(name);
}

static int oob_write(const char *name, u8 id, u16 address)
{
	u16 before[REGISTER_WORDS];
	int len;

	arm_receiver();
	memcpy(before, test, sizeof(before));
	len = build_fc06(id, address, 0xBEEF);
	if (!feed_bytes(frame, len))
		return fail(name, "frame was not assembled");
	comm_task_once();
	if (!register_file_equals(before))
		return fail(name, "out-of-range write modified the register file");
	return pass(name);
}

static int test_write_address_300(void)
{
	return oob_write("write_address_300", METER_ID, 300);
}

static int test_write_address_1000(void)
{
	return oob_write("write_address_1000", METER_ID, 1000);
}

static int test_write_address_500_broadcast(void)
{
	return oob_write("write_address_500_broadcast", BROADCAST_ID, 500);
}

static int test_write_address_750_id_zero(void)
{
	return oob_write("write_address_750_id_zero", 0, 750);
}

static int oob_read(const char *name, u8 id, u16 address, u16 quantity)
{
	u16 before[REGISTER_WORDS];
	int len;

	arm_receiver();
	test[20] = 0x2222;
	test[100] = 0x3333;
	memcpy(before, test, sizeof(before));
	len = build_fc03(id, address, quantity);
	if (!feed_bytes(frame, len))
		return fail(name, "frame was not assembled");
	comm_task_once();
	if (!register_file_equals(before))
		return fail(name, "read modified the register file");
	return pass(name);
}

static int test_read_address_300(void)
{
	return oob_read("read_address_300", METER_ID, 300, 1);
}

static int test_read_address_1001(void)
{
	return oob_read("read_address_1001", METER_ID, 1001, 1);
}

static int test_read_span_crosses_end(void)
{
	/* 298 and 299 are inside the file. 300 and 301 are not. */
	return oob_read("read_span_crosses_end", METER_ID, 298, 4);
}

static int test_read_address_400_broadcast(void)
{
	return oob_read("read_address_400_broadcast", BROADCAST_ID, 400, 1);
}

static int test_read_address_900_id_zero(void)
{
	return oob_read("read_address_900_id_zero", 0, 900, 2);
}

/*
 * Function 16 is accepted and answered, and this handler does not index the
 * register file for it. The test still requires that a high address does not
 * touch memory outside the file, so a later change that adds that index is
 * covered.
 */
static int test_multiple_write_high_address(void)
{
	const char *name = "multiple_write_high_address";
	u16 before[REGISTER_WORDS];
	int len;

	arm_receiver();
	memcpy(before, test, sizeof(before));
	len = build_fc16(METER_ID, 300, 0xBEEF);
	if (!feed_bytes(frame, len))
		return fail(name, "frame was not assembled");
	comm_task_once();
	if (!register_file_equals(before))
		return fail(name, "multiple write modified the register file through an out-of-range address");
	return pass(name);
}

struct named_test {
	const char *name;
	int (*fn)(void);
};

static struct named_test tests[] = {
	{ "in_range_write_and_read", test_in_range_write_and_read },
	{ "bad_crc_does_not_write", test_bad_crc_does_not_write },
	{ "wrong_id_does_not_write", test_wrong_id_does_not_write },
	{ "write_address_300", test_write_address_300 },
	{ "write_address_1000", test_write_address_1000 },
	{ "write_address_500_broadcast", test_write_address_500_broadcast },
	{ "write_address_750_id_zero", test_write_address_750_id_zero },
	{ "read_address_300", test_read_address_300 },
	{ "read_address_1001", test_read_address_1001 },
	{ "read_span_crosses_end", test_read_span_crosses_end },
	{ "read_address_400_broadcast", test_read_address_400_broadcast },
	{ "read_address_900_id_zero", test_read_address_900_id_zero },
	{ "multiple_write_high_address", test_multiple_write_high_address },
};

static int guard_is_armed(void)
{
	uintptr_t end = (uintptr_t)&test[REGISTER_WORDS];
	pid_t pid;
	int status;

	if (end != (uintptr_t)regfile_guard_start || ((end & 4095u) != 0)) {
		fprintf(stderr, "register file does not end on the guard boundary\n");
		return 0;
	}
	if (mprotect(regfile_guard_start,
		     (size_t)(regfile_guard_end - regfile_guard_start),
		     PROT_NONE) != 0) {
		perror("mprotect");
		return 0;
	}
	pid = fork();
	if (pid < 0) {
		perror("fork");
		return 0;
	}
	if (pid == 0) {
		volatile u16 *past = (volatile u16 *)regfile_guard_start;
		*past = 1;
		_exit(0);
	}
	if (waitpid(pid, &status, 0) < 0)
		return 0;
	return WIFSIGNALED(status);
}

int main(int argc, char **argv)
{
	size_t i;

	if (!guard_is_armed()) {
		fprintf(stderr, "guard page after the register file is not active\n");
		return 2;
	}

	if (argc != 2) {
		fprintf(stderr, "usage: %s <test-name>\n", argv[0]);
		for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
			fprintf(stderr, "  %s\n", tests[i].name);
		return 2;
	}
	for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
		if (strcmp(argv[1], tests[i].name) == 0)
			return tests[i].fn();
	}
	fprintf(stderr, "unknown test %s\n", argv[1]);
	return 2;
}
