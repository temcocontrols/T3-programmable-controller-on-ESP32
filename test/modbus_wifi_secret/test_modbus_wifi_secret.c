/* Host execution of the firmware Modbus TCP and serial handlers.
 * Hardware, flash, and the Wi-Fi driver are not linked. The handlers under
 * test are the ones in main/modbus.c and main/tcp_server.c. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

#include "define.h"
#include "modbus.h"
#include "wifi.h"

STR_SSID SSID_Info;

/* Obvious placeholder. Not a passphrase from the product. */
static const char k_placeholder[] = "PLACEHOLDER-WIFI-SECRET";

extern uint16_t crc16(uint8_t *p, uint8_t length);
int Modbus_Tcp(uint16_t len, int sock, uint8_t *rx_buffer);
bool checkdata(uint8_t *data, uint16_t len);
void responseCmd(uint8 type, uint8 *pData);
extern unsigned char bacnet_to_modbus[300];

static uint8_t last_tx[512];
static size_t last_tx_len;
static unsigned tx_count;

ssize_t __wrap_send(int sock, const void *buf, size_t len, int flags)
{
	(void)sock;
	(void)flags;
	assert(len <= sizeof(last_tx));
	memcpy(last_tx, buf, len);
	last_tx_len = len;
	tx_count++;
	return (ssize_t)len;
}

int uart_write_bytes(int port, const void *data, size_t len)
{
	(void)port;
	assert(len <= sizeof(last_tx));
	memcpy(last_tx, data, len);
	last_tx_len = len;
	tx_count++;
	return (int)len;
}

static void clear_tx(void)
{
	memset(last_tx, 0, sizeof(last_tx));
	last_tx_len = 0;
	tx_count = 0;
}

static void set_placeholder(void)
{
	memset(&SSID_Info, 0, sizeof(SSID_Info));
	memcpy(SSID_Info.name, "placeholder-station", 19);
	memcpy(SSID_Info.password, k_placeholder, sizeof(k_placeholder));
	Modbus.address = 1;
	Modbus.tcp_port = 502;
	Modbus.mini_type = 0;
}

/* Register image the handler emits on a little-endian target: each 16-bit
 * word is returned high byte first, so adjacent passphrase bytes swap. */
static void register_image(const uint8_t *src, size_t n, uint8_t *dst)
{
	size_t i;
	for (i = 0; i + 1 < n; i += 2) {
		dst[i] = src[i + 1];
		dst[i + 1] = src[i];
	}
	if (i < n)
		dst[i] = src[i];
}

static int contains(const uint8_t *hay, size_t hay_len, const uint8_t *needle, size_t needle_len)
{
	size_t i;
	if (needle_len == 0 || hay_len < needle_len)
		return 0;
	for (i = 0; i + needle_len <= hay_len; i++) {
		if (memcmp(hay + i, needle, needle_len) == 0)
			return 1;
	}
	return 0;
}

static int slice_is_secret(const uint8_t *slice, size_t n)
{
	size_t i;
	if (n < 2)
		return 0;
	for (i = 0; i < n; i++) {
		if (slice[i] != 0)
			return 1;
	}
	return 0;
}

/* True when the reply carries the passphrase bytes for this register span.
 * All-zero words are not treated as the passphrase: the protocol header
 * contains zero bytes, and a cleared field is not a disclosure. */
static int response_discloses_span(unsigned addr, unsigned qty)
{
	uint8_t image[sizeof(SSID_Info.password)];
	uint8_t raw[sizeof(SSID_Info.password)];
	uint8_t got_reg[64];
	uint8_t got_raw[64];
	unsigned n = 0;
	unsigned i;
	register_image((const uint8_t *)SSID_Info.password, sizeof(SSID_Info.password), image);
	memcpy(raw, SSID_Info.password, sizeof(raw));
	for (i = 0; i < qty; i++) {
		unsigned reg = addr + i;
		unsigned off;
		if (reg < MODBUS_WIFI_PASS_START || reg > MODBUS_WIFI_PASS_END)
			continue;
		off = (reg - MODBUS_WIFI_PASS_START) * 2;
		got_reg[n] = image[off];
		got_reg[n + 1] = image[off + 1];
		got_raw[n] = raw[off];
		got_raw[n + 1] = raw[off + 1];
		n += 2;
	}
	if (!slice_is_secret(got_reg, n))
		return 0;
	if (contains(last_tx, last_tx_len, got_reg, n))
		return 1;
	if (contains(last_tx, last_tx_len, got_raw, n))
		return 1;
	return 0;
}

static void put_u16(uint8_t *p, unsigned v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static size_t tcp_read(uint8_t *frame, unsigned unit, unsigned addr, unsigned qty)
{
	memset(frame, 0, 64);
	put_u16(frame + 0, 0x0001);
	put_u16(frame + 2, 0x0000);
	put_u16(frame + 4, 6);
	frame[6] = (uint8_t)unit;
	frame[7] = READ_VARIABLES;
	put_u16(frame + 8, addr);
	put_u16(frame + 10, qty);
	return 12;
}

static size_t tcp_write_multiple(uint8_t *frame, unsigned unit, unsigned addr,
		const uint8_t *data, unsigned nbytes)
{
	unsigned qty = nbytes / 2;
	memset(frame, 0, 128);
	put_u16(frame + 0, 0x0002);
	put_u16(frame + 2, 0x0000);
	put_u16(frame + 4, (unsigned)(7 + nbytes));
	frame[6] = (uint8_t)unit;
	frame[7] = MULTIPLE_WRITE;
	put_u16(frame + 8, addr);
	put_u16(frame + 10, qty);
	frame[12] = (uint8_t)nbytes;
	memcpy(frame + 13, data, nbytes);
	return 13 + nbytes;
}

static size_t tcp_write_single_with_tail(uint8_t *frame, unsigned unit, unsigned addr,
		const uint8_t *tail, unsigned nbytes)
{
	memset(frame, 0, 128);
	put_u16(frame + 0, 0x0003);
	put_u16(frame + 2, 0x0000);
	put_u16(frame + 4, 6);
	frame[6] = (uint8_t)unit;
	frame[7] = WRITE_VARIABLES;
	put_u16(frame + 8, addr);
	put_u16(frame + 10, 0);
	memcpy(frame + 13, tail, nbytes);
	return 13 + nbytes;
}

static void append_crc(uint8_t *frame, size_t pdu_len)
{
	uint16_t crc = crc16(frame, (uint8_t)pdu_len);
	frame[pdu_len] = (uint8_t)(crc >> 8);
	frame[pdu_len + 1] = (uint8_t)crc;
}

static int g_failures;

static void expect_no_disclosure(const char *name, unsigned addr, unsigned qty)
{
	if (response_discloses_span(addr, qty)) {
		fprintf(stderr, "FAIL %s: response disclosed the station passphrase\n", name);
		g_failures++;
	}
}

static void expect_password_unchanged(const char *name, const char *saved)
{
	if (memcmp(SSID_Info.password, saved, sizeof(SSID_Info.password)) != 0) {
		fprintf(stderr, "FAIL %s: stored passphrase was replaced\n", name);
		g_failures++;
	}
}

static void test_tcp_read(unsigned unit, const char *name)
{
	uint8_t frame[128];
	size_t len = tcp_read(frame, unit, MODBUS_WIFI_PASS_START,
			MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
	clear_tx();
	set_placeholder();
	assert(Modbus_Tcp((uint16_t)len, 3, frame) >= 0);
	expect_no_disclosure(name, MODBUS_WIFI_PASS_START,
			MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
}

static void test_tcp_read_span(unsigned addr, unsigned qty, const char *name)
{
	uint8_t frame[128];
	size_t len;
	set_placeholder();
	len = tcp_read(frame, 1, addr, qty);
	clear_tx();
	assert(Modbus_Tcp((uint16_t)len, 3, frame) >= 0);
	expect_no_disclosure(name, addr, qty);
}

static void test_tcp_write_multiple(void)
{
	uint8_t frame[128];
	uint8_t replacement[32];
	char saved[32];
	size_t len;
	memset(replacement, 0x5a, sizeof(replacement));
	set_placeholder();
	memcpy(saved, SSID_Info.password, sizeof(saved));
	len = tcp_write_multiple(frame, 1, MODBUS_WIFI_PASS_START, replacement, sizeof(replacement));
	clear_tx();
	assert(Modbus_Tcp((uint16_t)len, 3, frame) >= 0);
	expect_password_unchanged("tcp multiple write of passphrase registers", saved);
}

static void test_tcp_write_single(void)
{
	uint8_t frame[128];
	uint8_t replacement[32];
	char saved[32];
	size_t len;
	memset(replacement, 0xa5, sizeof(replacement));
	set_placeholder();
	memcpy(saved, SSID_Info.password, sizeof(saved));
	len = tcp_write_single_with_tail(frame, 255, MODBUS_WIFI_PASS_START, replacement, sizeof(replacement));
	clear_tx();
	assert(Modbus_Tcp((uint16_t)len, 3, frame) >= 0);
	expect_password_unchanged("tcp single write of first passphrase register", saved);
}

static void test_tcp_other_unit_does_not_disclose(void)
{
	uint8_t frame[128];
	size_t len;
	set_placeholder();
	len = tcp_read(frame, 9, MODBUS_WIFI_PASS_START,
			MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
	clear_tx();
	assert(Modbus_Tcp((uint16_t)len, 3, frame) >= 0);
	expect_no_disclosure("tcp read with a unit id that is not the device or broadcast",
			MODBUS_WIFI_PASS_START, MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
}

static void test_serial_read(unsigned unit, const char *name)
{
	uint8_t frame[16];
	uint8_t response[512];
	uint16_t response_len = 0;
	set_placeholder();
	Modbus.com_config[0] = MODBUS_SLAVE;
	memset(frame, 0, sizeof(frame));
	frame[0] = (uint8_t)unit;
	frame[1] = READ_VARIABLES;
	put_u16(frame + 2, MODBUS_WIFI_PASS_START);
	put_u16(frame + 4, MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
	append_crc(frame, 6);
	assert(checkdata(frame, 8));
	clear_tx();
	responseModbusCmd(SERIAL, frame, 8, response, &response_len, 0);
	expect_no_disclosure(name, MODBUS_WIFI_PASS_START,
			MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
}

static void test_serial_write_multiple(void)
{
	uint8_t frame[80];
	uint8_t response[512];
	uint16_t response_len = 0;
	uint8_t replacement[32];
	char saved[32];
	memset(replacement, 0x3c, sizeof(replacement));
	set_placeholder();
	Modbus.com_config[0] = MODBUS_SLAVE;
	memcpy(saved, SSID_Info.password, sizeof(saved));
	memset(frame, 0, sizeof(frame));
	frame[0] = 0; /* checkdata also accepts address 0 */
	frame[1] = MULTIPLE_WRITE;
	put_u16(frame + 2, MODBUS_WIFI_PASS_START);
	put_u16(frame + 4, 16);
	frame[6] = 32;
	memcpy(frame + 7, replacement, sizeof(replacement));
	append_crc(frame, 7 + sizeof(replacement));
	assert(checkdata(frame, (uint16_t)(9 + sizeof(replacement))));
	clear_tx();
	responseModbusCmd(SERIAL, frame, (uint16_t)(9 + sizeof(replacement)), response, &response_len, 0);
	expect_password_unchanged("serial multiple write of passphrase registers", saved);
}

static void test_bacnet_read(void)
{
	uint8_t frame[16];
	set_placeholder();
	memset(frame, 0, sizeof(frame));
	frame[0] = Modbus.address;
	frame[1] = READ_VARIABLES;
	put_u16(frame + 2, MODBUS_WIFI_PASS_START);
	put_u16(frame + 4, MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
	memset(bacnet_to_modbus, 0, 64);
	responseCmd(BAC_TO_MODBUS, frame);
	memcpy(last_tx, bacnet_to_modbus, 64);
	last_tx_len = 64;
	expect_no_disclosure("bacnet private transfer read", MODBUS_WIFI_PASS_START,
			MODBUS_WIFI_PASS_END - MODBUS_WIFI_PASS_START + 1);
}

static void test_bacnet_write(void)
{
	uint8_t frame[80];
	uint8_t replacement[32];
	char saved[32];
	memset(replacement, 0x11, sizeof(replacement));
	set_placeholder();
	memcpy(saved, SSID_Info.password, sizeof(saved));
	memset(frame, 0, sizeof(frame));
	frame[0] = Modbus.address;
	frame[1] = MULTIPLE_WRITE;
	put_u16(frame + 2, MODBUS_WIFI_PASS_START);
	put_u16(frame + 4, 16);
	frame[6] = 32;
	memcpy(frame + 7, replacement, sizeof(replacement));
	responseCmd(BAC_TO_MODBUS, frame);
	expect_password_unchanged("bacnet private transfer multiple write", saved);
}

int main(void)
{
	test_tcp_read(1, "tcp read with device unit id");
	test_tcp_read(255, "tcp read with broadcast unit id");
	test_tcp_read_span(MODBUS_WIFI_PASS_START + 1, 1, "tcp read of a single passphrase register");
	test_tcp_read_span(MODBUS_WIFI_SSID_END, 2, "tcp read spanning into the passphrase");
	test_tcp_write_multiple();
	test_tcp_write_single();
	test_tcp_other_unit_does_not_disclose();
	test_serial_read(1, "serial read with device address");
	test_serial_read(255, "serial read with broadcast address");
	test_serial_read(0, "serial read with address 0");
	test_serial_write_multiple();
	test_bacnet_read();
	test_bacnet_write();

	if (g_failures) {
		fprintf(stderr, "%d security check(s) failed\n", g_failures);
		return 1;
	}
	return 0;
}
