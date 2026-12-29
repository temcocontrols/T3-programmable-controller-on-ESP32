/* Confirmed private-transfer reads must not write past the response
 * buffer or past the source object. The length comes from the request
 * that npdu_handler delivers; it is not passed in beside the packet.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "bacnet.h"
#include "bacdef.h"
#include "npdu.h"
#include "apdu.h"
#include "ptransfer.h"
#include "bacdcode.h"
#include "bacstr.h"
#include "user_data.h"

extern int host_response_sent;
extern int host_response_len;
extern uint8_t host_response[MAX_APDU];
extern int host_uart_len;

static int g_failures;

static void expect(int cond, const char *name, const char *detail)
{
	if (cond)
		return;
	fprintf(stderr, "FAIL %s: %s\n", name, detail);
	g_failures++;
}

static void reset_capture(void)
{
	host_response_sent = 0;
	host_response_len = -1;
	host_uart_len = -1;
	memset(host_response, 0, sizeof(host_response));
}

static int build_confirmed_read(
	uint8_t *apdu,
	size_t cap,
	uint8_t command,
	uint8_t start_instance,
	uint8_t end_instance,
	uint16_t entity_size)
{
	uint8_t header[7];
	uint8_t params[32];
	BACNET_OCTET_STRING octet;
	BACNET_PRIVATE_TRANSFER_DATA data;
	int plen;
	int alen;

	memset(&octet, 0, sizeof(octet));
	memset(&data, 0, sizeof(data));
	header[0] = 7;
	header[1] = 0;
	header[2] = command;
	header[3] = start_instance;
	header[4] = end_instance;
	header[5] = (uint8_t)(entity_size & 0xff);
	/* The handler keeps only bit 0 of this byte as the high half of entity size. */
	header[6] = (uint8_t)((entity_size >> 8) & 0x01);
	if (!octetstring_init(&octet, header, sizeof(header)))
		return -1;
	plen = encode_application_octet_string(params, &octet);
	if (plen <= 0 || (size_t)plen > sizeof(params))
		return -1;
	data.vendorID = 0;
	data.serviceNumber = 1;
	data.serviceParameters = params;
	data.serviceParametersLen = plen;
	alen = ptransfer_encode_apdu(apdu, 7, &data);
	if (alen <= 0 || (size_t)alen > cap)
		return -1;
	return alen;
}

/* Same delivery npdu_handler uses for a local confirmed request. */
static void deliver_on_bacnet_ip(
	uint8_t command,
	uint8_t start_instance,
	uint8_t end_instance,
	uint16_t entity_size)
{
	uint8_t apdu[128];
	uint8_t pdu[256];
	BACNET_NPDU_DATA npdu_data;
	BACNET_ADDRESS src;
	int alen;
	int nlen;

	reset_capture();
	memset(&npdu_data, 0, sizeof(npdu_data));
	memset(&src, 0, sizeof(src));
	npdu_data.protocol_version = BACNET_PROTOCOL_VERSION;
	npdu_data.data_expecting_reply = true;
	alen = build_confirmed_read(apdu, sizeof(apdu), command, start_instance,
		end_instance, entity_size);
	if (alen < 0) {
		expect(0, "build", "confirmed private transfer did not encode");
		return;
	}
	nlen = npdu_encode_pdu(pdu, NULL, NULL, &npdu_data);
	if (nlen <= 0 || (size_t)(nlen + alen) > sizeof(pdu)) {
		expect(0, "build", "npdu did not encode");
		return;
	}
	memcpy(pdu + nlen, apdu, (size_t)alen);
	npdu_handler(&src, pdu, (uint16_t)(nlen + alen), BAC_IP);
}

static void deliver_on_private_modbus(
	uint8_t command,
	uint8_t start_instance,
	uint8_t end_instance,
	uint16_t entity_size)
{
	uint8_t frame[32];

	reset_capture();
	memset(frame, 0, sizeof(frame));
	/* Bytes 7 and 8 are the private header's length and the copy length
	 * into the decoded parameter buffer. Seven bytes carries the header. */
	frame[7] = 7;
	frame[8] = 0;
	frame[9] = command;
	frame[10] = start_instance;
	frame[11] = end_instance;
	frame[12] = (uint8_t)(entity_size & 0xff);
	frame[13] = (uint8_t)((entity_size >> 8) & 0x01);
	handler_private_transfer(frame, sizeof(frame), NULL, 0xa0);
}

static int response_fits_buffer(void)
{
	uint8_t tag_number = 0;
	uint32_t len_value = 0;
	int tag_len;

	if (!host_response_sent)
		return 1;
	if (host_response_len < 0 || host_response_len > MAX_APDU)
		return 0;
	if (host_response_len == 0)
		return 1;
	tag_len = decode_tag_number_and_value(host_response, &tag_number, &len_value);
	if (tag_len <= 0)
		return 0;
	if (tag_number != BACNET_APPLICATION_TAG_OCTET_STRING)
		return 0;
	/* The encoded reply is what was copied into the stack buffer. */
	if (len_value > MAX_APDU)
		return 0;
	return 1;
}

static void assert_no_overflow(const char *name)
{
	expect(response_fits_buffer(), name,
		"reply is larger than the response buffer");
	expect(host_uart_len < 0 || host_uart_len <= MAX_APDU, name,
		"serial reply length exceeds the response buffer");
}

static void test_user_table_attack(void)
{
	const char *name = "user_table_read_stack";
	/* Start 0, end 1, entity size 400 -> copy length 800 into a 600-byte buffer. */
	deliver_on_bacnet_ip(READUSER_T3000, 0, 1, 400);
	assert_no_overflow(name);
	/* A reply may be omitted. It must not carry more user-table bytes
	 * than the table holds, and it must fit after the private header. */
	if (host_response_sent && host_response_len > 0 && host_response_len <= MAX_APDU) {
		uint8_t tag_number = 0;
		uint32_t len_value = 0;
		BACNET_OCTET_STRING decoded;
		int tag_len = decode_tag_number_and_value(host_response, &tag_number, &len_value);
		memset(&decoded, 0, sizeof(decoded));
		if (tag_len > 0 && tag_number == BACNET_APPLICATION_TAG_OCTET_STRING)
			decode_octet_string(&host_response[tag_len], len_value, &decoded);
		expect(decoded.length <= sizeof(passwords) + USER_DATA_HEADER_LEN, name,
			"reply contains more bytes than the user table plus its header");
	}
}

static void test_program_code_attack(void)
{
	const char *name = "program_code_read_stack";
	/* Program code is larger than the copy, so a failure here is the
	 * write past the stack buffer rather than a short source. */
	memset(prg_code, 0x3c, sizeof(prg_code));
	deliver_on_bacnet_ip(READPROGRAMCODE_T3000, 0, 1, 400);
	assert_no_overflow(name);
}

static void test_shared_read_commands(void)
{
	static const uint8_t commands[] = {
		READTABLE_T3000,
		READVARUNIT_T3000,
		READEXT_IO_T3000,
		READ_EMAIL_ALARM,
		READ_MSV_COMMAND,
		READ_PVAR,
		READTIME_COMMAND,
		READPROGRAM_T3000,
		READWEEKLYROUTINE_T3000,
		READANNUALROUTINE_T3000,
		READTIMESCHEDULE_T3000,
		READANNUALSCHEDULE_T3000,
		READ_SCHEDULE_FLAG,
		READALARM_T3000,
		READUNIT_T3000,
		READSCREEN_T3000,
		READGROUPELEMENTS_T3000,
		READ_JSON_SCREEN,
		READ_JSON_ITEM,
		READREMOTEPOINT,
		READMONITOR_T3000,
		READCONTROLLER_T3000,
		READ_MISC,
		READ_SETTING,
		GET_PANEL_INFO,
		READ_BACNET_TO_MDOBUS,
	};
	size_t i;

	for (i = 0; i < sizeof(commands); i++) {
		char name[64];
		snprintf(name, sizeof(name), "shared_read_%u", (unsigned)commands[i]);
		deliver_on_bacnet_ip(commands[i], 0, 1, 400);
		assert_no_overflow(name);
	}
}

static void test_modbus_user_and_program(void)
{
	deliver_on_private_modbus(READUSER_T3000, 0, 1, 400);
	assert_no_overflow("modbus_user_table_read");
	deliver_on_private_modbus(READPROGRAMCODE_T3000, 0, 1, 400);
	assert_no_overflow("modbus_program_code_read");
}

static void test_fitting_user_read_returns_record(void)
{
	const char *name = "fitting_user_table_read";
	uint8_t tag_number = 0;
	uint32_t len_value = 0;
	BACNET_OCTET_STRING decoded;
	int tag_len;
	size_t record = sizeof(Password_point);

	memset(passwords, 0, sizeof(passwords));
	memset(passwords[0].name, 0x11, sizeof(passwords[0].name));
	passwords[0].access_level = 3;
	deliver_on_bacnet_ip(READUSER_T3000, 0, 0, (uint16_t)record);
	assert_no_overflow(name);
	expect(host_response_sent, name, "a read that fits was not answered");
	tag_len = decode_tag_number_and_value(host_response, &tag_number, &len_value);
	expect(tag_len > 0 && tag_number == BACNET_APPLICATION_TAG_OCTET_STRING, name,
		"reply is not an octet string");
	memset(&decoded, 0, sizeof(decoded));
	expect(tag_len > 0 && decode_octet_string(&host_response[tag_len], len_value, &decoded) > 0,
		name, "reply octet string did not decode");
	expect(decoded.length >= USER_DATA_HEADER_LEN + record, name,
		"reply dropped the user record");
	expect(decoded.length <= sizeof(passwords) + USER_DATA_HEADER_LEN, name,
		"reply read past the user table");
	if (decoded.length >= USER_DATA_HEADER_LEN + record) {
		expect(memcmp(&decoded.value[USER_DATA_HEADER_LEN], &passwords[0], record) == 0,
			name, "reply user record does not match the stored record");
	}
}

int main(int argc, char **argv)
{
	const char *only = argc > 1 ? argv[1] : NULL;
	if (!only || strcmp(only, "user") == 0)
		test_user_table_attack();
	if (!only || strcmp(only, "program") == 0)
		test_program_code_attack();
	if (!only || strcmp(only, "shared") == 0)
		test_shared_read_commands();
	if (!only || strcmp(only, "modbus") == 0)
		test_modbus_user_and_program();
	if (!only || strcmp(only, "fitting") == 0)
		test_fitting_user_read_returns_record();
	if (g_failures) {
		fprintf(stderr, "%d assertion(s) failed\n", g_failures);
		return 1;
	}
	printf("private transfer read bounds: ok\n");
	return 0;
}
