/* Security tests for the BACnet private-transfer copy length.
   A request is delivered the way the product delivers it: BVLC original-unicast
   NPDU, then npdu_handler, then the confirmed-private-transfer service.
   The serial cases call handler_private_transfer the way the UART slave task
   does, after the same CRC gate. The tests fail while a declared length can
   write or read outside the destination object or the received buffer. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
extern void _exit(int status);
#include "bacnet.h"
#include "bip.h"
#include "ptransfer.h"
#include "bacapp.h"
#include "bacdcode.h"
#include "bacstr.h"
#include "user_data.h"
#include "define.h"

#ifndef __SANITIZE_ADDRESS__
#error These tests must be built with -fsanitize=address so an out-of-bounds copy fails.
#endif

extern uint16_t bip_len;
extern STR_MODBUS Modbus;
extern Password_point passwords[MAX_PASSW];
extern Str_program_point programs[MAX_PRGS];
extern U8_T prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
extern U8_T far bacnet_to_modbus[300];

bool checkdata(uint8_t *data, uint16_t len);
uint16_t crc16(uint8_t *p, uint8_t length);

#define MARK_OLD 0x11
#define MARK_NEW 0xA5

static void require(int cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "assertion failed: %s\n", what);
        _exit(1);
    }
}

static void fill_header(uint8_t *p, uint16_t total, uint8_t command,
    uint8_t start, uint8_t end, uint16_t entity, uint8_t packet_index)
{
    p[0] = (uint8_t)(total & 0xff);
    p[1] = (uint8_t)(total >> 8);
    p[2] = command;
    p[3] = start;
    p[4] = end;
    p[5] = (uint8_t)(entity & 0xff);
    p[6] = (uint8_t)(((entity >> 8) & 0x01) | ((packet_index << 1) & 0xfe));
}

/* Confirmed private transfer inside a BACnet/IP original-unicast NPDU. */
static void deliver_bip(const uint8_t *body, uint16_t body_len)
{
    BACNET_OCTET_STRING octet;
    BACNET_PRIVATE_TRANSFER_DATA data;
    uint8_t params[MAX_APDU];
    uint8_t apdu[MAX_APDU];
    uint8_t packet[MAX_APDU];
    BACNET_ADDRESS src;
    int params_len;
    int apdu_len;
    uint16_t bvll_len;
    uint16_t pdu_len;
    struct sockaddr_in sin;

    require(octetstring_init(&octet, (uint8_t *)body, body_len), "octet fits");
    params_len = encode_application_octet_string(params, &octet);
    require(params_len > 0, "octet encoded");

    memset(&data, 0, sizeof(data));
    data.vendorID = 148;
    data.serviceNumber = 1;
    data.serviceParameters = params;
    data.serviceParametersLen = params_len;
    apdu_len = ptransfer_encode_apdu(apdu, 1, &data);
    require(apdu_len > 0, "apdu encoded");
    require(6 + apdu_len < MAX_APDU, "datagram fits the receive buffer");

    bvll_len = (uint16_t)(4 + 2 + apdu_len);
    memset(packet, 0, sizeof(packet));
    packet[0] = BVLL_TYPE_BACNET_IP;
    packet[1] = 10; /* BVLC_ORIGINAL_UNICAST_NPDU */
    packet[2] = (uint8_t)(bvll_len >> 8);
    packet[3] = (uint8_t)(bvll_len & 0xff);
    packet[4] = 1; /* BACnet protocol version */
    packet[5] = 0x04; /* data expecting reply, no routing */
    memcpy(&packet[6], apdu, (size_t)apdu_len);

    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_addr.s_addr = htonl(0x0a000002);
    sin.sin_port = (uint16_t)((47808 >> 8) | ((47808 & 0xff) << 8));
    bip_set_source_addr(&sin);
    bip_len = bvll_len;

    memset(&src, 0, sizeof(src));
    pdu_len = bip_receive(&src, packet, sizeof(packet), BAC_IP);
    require(pdu_len > 0, "bip_receive accepted the unicast NPDU");
    npdu_handler(&src, packet, pdu_len, BAC_IP);
}

static void seal_objects(void)
{
    memset(passwords, MARK_OLD, sizeof(passwords));
    memset(programs, MARK_OLD, sizeof(programs));
    memset(prg_code, MARK_OLD, sizeof(prg_code));
    memset(bacnet_to_modbus, MARK_OLD, 300);
}

static int unchanged(const void *p, size_t n)
{
    const uint8_t *b = p;
    size_t i;
    for (i = 0; i < n; i++) {
        if (b[i] != MARK_OLD)
            return 0;
    }
    return 1;
}

/* A fitting user-table write still updates only that password entry. */
void test_fitting_user_write_stays_inside_entry(void)
{
    uint8_t body[64];
    uint16_t entity = (uint16_t)sizeof(Password_point);
    uint16_t total = (uint16_t)(entity + USER_DATA_HEADER_LEN);

    require(entity <= 511, "one password entry fits the 9-bit entity size");
    seal_objects();
    memset(body, 0, sizeof(body));
    fill_header(body, total, WRITEUSER_T3000, 0, 0, entity, 0);
    memset(body + USER_DATA_HEADER_LEN, MARK_NEW, entity);
    deliver_bip(body, total);

    require(memcmp((uint8_t *)&passwords[0], body + USER_DATA_HEADER_LEN, entity) == 0,
        "addressed password entry was written");
    require(unchanged(&passwords[1], sizeof(passwords) - sizeof(passwords[0])),
        "other password entries unchanged");
    require(unchanged(programs, sizeof(programs)), "program table unchanged");
}

/* 511-byte user write: header fields agree, the table is smaller. */
void test_user_write_cannot_pass_password_table(void)
{
    uint8_t body[600];
    uint16_t copy_len = 511;
    uint16_t total = (uint16_t)(copy_len + USER_DATA_HEADER_LEN);

    require(sizeof(passwords) < copy_len, "511 bytes is past the password table");
    require(total <= MAX_OCTET_STRING_BYTES, "511-byte write fits a received octet string");
    seal_objects();
    memset(body, MARK_NEW, sizeof(body));
    fill_header(body, total, WRITEUSER_T3000, 0, 0, copy_len, 0);
    deliver_bip(body, total);
    require(unchanged(programs, sizeof(programs)),
        "user write left the program table untouched");
}

/* Program-object write aimed at the last entry with an entity larger than the entry. */
void test_program_write_cannot_pass_program_table(void)
{
    uint8_t body[600];
    uint8_t start = (uint8_t)(MAX_PRGS - 1);
    uint16_t entity = 200;
    uint16_t total = (uint16_t)(entity + USER_DATA_HEADER_LEN);
    size_t remain;

    remain = sizeof(programs) - (size_t)start * sizeof(Str_program_point);
    require(entity > remain, "entity is larger than the bytes left in programs");
    require(start <= MAX_PRGS, "end index is one the handler accepts");
    seal_objects();
    memset(body, MARK_NEW, sizeof(body));
    fill_header(body, total, WRITEPROGRAM_T3000, start, start, entity, 0);
    deliver_bip(body, total);
    require(unchanged(prg_code, sizeof(prg_code)),
        "program write did not spill into program code");
}

/* Packet index 127 selects CODE_ELEMENT * 127, past the program-code array. */
void test_program_code_index_stays_inside_array(void)
{
    uint8_t body[64];
    uint16_t entity = 32;
    uint16_t total = (uint16_t)(entity + USER_DATA_HEADER_LEN);
    unsigned index = 127;
    size_t offset = (size_t)CODE_ELEMENT * index;

    require(offset >= sizeof(prg_code), "packet index 127 is outside prg_code");
    seal_objects();
    memset(body, MARK_NEW, sizeof(body));
    fill_header(body, total, WRITEPROGRAMCODE_T3000, 0, 0, entity, (uint8_t)index);
    deliver_bip(body, total);
    require(unchanged(prg_code, sizeof(prg_code)),
        "out-of-range program-code index did not modify program code");
    require(unchanged(programs, sizeof(programs)),
        "out-of-range program-code index did not modify the program table");
}

/* Declared length larger than bacnet_to_modbus[300], with no header agreement check. */
void test_modbus_bridge_length_stays_in_object(void)
{
    uint8_t body[600];
    uint16_t copy_len = 400;
    uint16_t total = (uint16_t)(copy_len + USER_DATA_HEADER_LEN);

    require(copy_len > 300, "400 bytes is past the bridge buffer");
    seal_objects();
    memset(body, MARK_NEW, sizeof(body));
    fill_header(body, total, WRITE_BACNET_TO_MDOBUS, 0, 1, 1, 0);
    deliver_bip(body, total);
    require(unchanged(bacnet_to_modbus, 300) ||
            memcmp(bacnet_to_modbus, body + USER_DATA_HEADER_LEN, 300) == 0,
        "bridge object was not written past its 300 bytes");
}

/* Copy that fills bacnet_to_modbus exactly, then the stack buffer at offset 7. */
void test_modbus_bridge_stack_copy_stays_in_buffer(void)
{
    uint8_t body[600];
    uint16_t copy_len = 300;
    uint16_t total = (uint16_t)(copy_len + USER_DATA_HEADER_LEN);

    seal_objects();
    memset(body, MARK_NEW, sizeof(body));
    fill_header(body, total, WRITE_BACNET_TO_MDOBUS, 0, 1, 1, 0);
    deliver_bip(body, total);
    /* Returning is the property: the 300-byte stack buffer must not be written
       at offset 7 for 300 bytes. ASan reports that write. The object itself
       may hold the 300-byte payload. */
    require(memcmp(bacnet_to_modbus, body + USER_DATA_HEADER_LEN, 300) == 0 ||
            unchanged(bacnet_to_modbus, 300),
        "bridge write either rejected or kept inside the object");
}

/* UART slave path: CRC gate, then handler_private_transfer(..., 0xa0). */
void test_serial_user_write_cannot_pass_password_table(void)
{
    uint8_t frame[512];
    uint16_t frame_len;
    uint16_t copy_len = (uint16_t)(sizeof(passwords) + 16);
    uint16_t total = (uint16_t)(copy_len + USER_DATA_HEADER_LEN);
    uint16_t crc;

    require(copy_len <= 511, "entity size the header can express");
    require(sizeof(passwords) < copy_len, "copy is past the password table");
    require(7 + total + 2 <= sizeof(frame), "frame fits the 512-byte UART buffer");
    seal_objects();
    memset(frame, 0, sizeof(frame));
    frame[0] = 255;
    frame[1] = TEMCO_MODBUS;
    fill_header(&frame[7], total, WRITEUSER_T3000, 0, 0, copy_len, 0);
    memset(&frame[7 + USER_DATA_HEADER_LEN], MARK_NEW, copy_len);
    crc = crc16(frame, (uint8_t)(7 + total));
    frame[7 + total] = (uint8_t)(crc >> 8);
    frame[7 + total + 1] = (uint8_t)crc;
    frame_len = (uint16_t)(7 + total + 2);
    require(checkdata(frame, frame_len), "serial frame passes the CRC gate");
    Modbus.address = 1;
    handler_private_transfer(frame, 0, NULL, 0xa0);
    require(unchanged(programs, sizeof(programs)),
        "serial user write left the program table untouched");
}

/* Declared length that passes the MAX_APDU-6 check but does not fit uart_rsv[512]. */
void test_serial_declared_length_stays_in_received_buffer(void)
{
    uint8_t frame[512];
    uint16_t declared = (uint16_t)(MAX_APDU - 6); /* accepted by the handler's only check */

    require(7 + declared > sizeof(frame), "declared length runs off the UART buffer");
    seal_objects();
    memset(frame, 0, sizeof(frame));
    frame[0] = 255;
    frame[1] = TEMCO_MODBUS;
    frame[7] = (uint8_t)(declared & 0xff);
    frame[8] = (uint8_t)(declared >> 8);
    frame[9] = WRITEUSER_T3000;
    handler_private_transfer(frame, 0, NULL, 0xa0);
    require(unchanged(passwords, sizeof(passwords)),
        "over-long serial length did not write the password table");
    require(unchanged(programs, sizeof(programs)),
        "over-long serial length did not write the program table");
}

void test_fitting_user_write_stays_inside_entry(void);
void test_user_write_cannot_pass_password_table(void);
void test_program_write_cannot_pass_program_table(void);
void test_program_code_index_stays_inside_array(void);
void test_modbus_bridge_length_stays_in_object(void);
void test_modbus_bridge_stack_copy_stays_in_buffer(void);
void test_serial_user_write_cannot_pass_password_table(void);
void test_serial_declared_length_stays_in_received_buffer(void);
