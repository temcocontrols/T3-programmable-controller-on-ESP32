/*
 * Security properties for Temco private transfer on BACnet/IP.
 *
 * An unauthenticated confirmed private transfer delivered the same way
 * bip_task delivers a UDP datagram (datalink_receive then npdu_handler)
 * must not disclose panel account secrets or the alarm-mailbox secret,
 * and must not replace panel accounts, mailbox settings, or control
 * programs. The username feature is enabled for these cases.
 *
 * These tests fail while that missing check is still present.
 *
 * Not covered here:
 * - Unconfirmed private transfer. The handler decodes only a confirmed
 *   APDU and then reads the parameter pointer, so that PDU type is not
 *   a reliable disclosure path.
 * - The UART private-modbus entry (protocol >= 0xa0) in main/modbus.c.
 * - READPROGRAM_T3000 and READPROGRAMCODE_T3000 (read of program text,
 *   not account or mailbox secrets).
 * - WRITE_SETTING / READ_SETTING and the other point-table commands.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "bacnet.h"
#include "bacdef.h"
#include "bacenum.h"
#include "bacdcode.h"
#include "bacstr.h"
#include "npdu.h"
#include "bip.h"
#include "datalink.h"
#include "handlers.h"
#include "ptransfer.h"
#include "user_data.h"
#include "define.h"
#include "txbuf.h"

#define USER_DATA_HEADER_LEN_LOCAL 7

extern STR_MODBUS Modbus;
extern uint8_t ChangeFlash;
extern uint16_t count_write_Flash;
extern U8_T flag_writing_code;
extern int bip_send_len;
extern uint8_t bip_send_buf[];
extern uint8_t PDUBuffer_BIP[];
extern uint16_t bip_len;

uint8_t ChangeFlash;
uint16_t count_write_Flash;
U16_T Code_total_length;
int16_t timezone;
uint8_t Daylight_Saving_Time;
uint8_t write_page_en[26];
Password_point passwords[MAX_PASSW];
Str_program_point programs[MAX_PRGS];
U8_T prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
Str_Email_point Email_Setting;
Str_Setting_Info Setting_Info;
Mon_Data *Graphi_data;
unsigned char Handler_Transmit_Buffer[3][MAX_PDU];
uint8_t PDUBuffer_BIP[MAX_APDU];
uint16_t bip_len;
uint8_t *bip_Data;

static int g_failures;

static const uint8_t k_panel_secret[9] = {
    'P', 'L', 'A', 'C', 'E', 'H', 'O', 'L', 'D'
};
static const uint8_t k_mailbox_secret[20] = {
    'M', 'A', 'I', 'L', 'B', 'O', 'X', '-', 'P', 'L',
    'A', 'C', 'E', 'H', 'O', 'L', 'D', 'E', 'R', '!'
};
static const uint8_t k_replacement_secret[9] = {
    'R', 'E', 'P', 'L', 'A', 'C', 'E', 'M', 'E'
};
static const uint8_t k_program_mark[4] = { 0x11, 0x22, 0x33, 0x44 };
static const uint8_t k_program_attack[4] = { 0x55, 0x66, 0x77, 0x88 };

static void expect(int cond, const char *name)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", name);
        g_failures++;
    } else {
        printf("PASS %s\n", name);
    }
}

static int contains(const uint8_t *hay, size_t hay_len, const uint8_t *needle, size_t nlen)
{
    size_t i;
    if (nlen == 0 || hay_len < nlen)
        return 0;
    for (i = 0; i + nlen <= hay_len; i++) {
        if (memcmp(hay + i, needle, nlen) == 0)
            return 1;
    }
    return 0;
}

static void put_header(uint8_t *b, uint16_t total, uint8_t cmd,
    uint8_t start, uint8_t end, uint16_t entity, uint8_t packet_index)
{
    b[0] = (uint8_t)(total & 0xff);
    b[1] = (uint8_t)(total >> 8);
    b[2] = cmd;
    b[3] = start;
    b[4] = end;
    b[5] = (uint8_t)(entity & 0xff);
    b[6] = (uint8_t)(((entity >> 8) & 0x01) | (packet_index << 1));
}

/* Feed one original-unicast confirmed private transfer through the
 * receive path bip_task uses after recvfrom. */
static int deliver_confirmed_private_transfer(const uint8_t *payload, uint16_t payload_len)
{
    uint8_t apdu[MAX_APDU];
    uint8_t svc[MAX_APDU];
    uint8_t npdu[MAX_PDU];
    BACNET_OCTET_STRING octet;
    BACNET_PRIVATE_TRANSFER_DATA data;
    BACNET_ADDRESS dest;
    BACNET_ADDRESS src;
    BACNET_NPDU_DATA npdu_data;
    BACNET_ADDRESS received_src;
    struct sockaddr_in sin;
    int svc_len;
    int apdu_len;
    int npdu_len;
    uint16_t packet_len;
    uint16_t pdu_len;

    memset(&data, 0, sizeof(data));
    memset(&dest, 0, sizeof(dest));
    memset(&src, 0, sizeof(src));
    memset(apdu, 0, sizeof(apdu));
    memset(svc, 0, sizeof(svc));
    memset(npdu, 0, sizeof(npdu));
    memset(PDUBuffer_BIP, 0, sizeof(PDUBuffer_BIP));
    bip_send_len = 0;
    memset(bip_send_buf, 0, MAX_MPDU_IP);

    if (!octetstring_init(&octet, (uint8_t *)payload, payload_len))
        return -1;
    svc_len = encode_application_octet_string(svc, &octet);
    if (svc_len <= 0)
        return -1;

    data.vendorID = 0;
    data.serviceNumber = 0;
    data.serviceParameters = svc;
    data.serviceParametersLen = svc_len;
    apdu_len = ptransfer_encode_apdu(apdu, 1, &data);
    if (apdu_len <= 0)
        return -1;

    dest.mac_len = 0;
    dest.net = 0;
    dest.len = 0;
    src.mac_len = 0;
    src.net = 0;
    src.len = 0;
    npdu_encode_npdu_data(&npdu_data, true, MESSAGE_PRIORITY_NORMAL);
    npdu_len = npdu_encode_pdu(npdu, &dest, &src, &npdu_data);
    if (npdu_len <= 0 || npdu_len + apdu_len + 4 > MAX_APDU)
        return -1;
    memcpy(npdu + npdu_len, apdu, (size_t)apdu_len);
    npdu_len += apdu_len;

    PDUBuffer_BIP[0] = BVLL_TYPE_BACNET_IP;
    PDUBuffer_BIP[1] = BVLC_ORIGINAL_UNICAST_NPDU;
    encode_unsigned16(&PDUBuffer_BIP[2], (uint16_t)(npdu_len + 4));
    memcpy(&PDUBuffer_BIP[4], npdu, (size_t)npdu_len);
    packet_len = (uint16_t)(npdu_len + 4);

    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_addr.s_addr = htonl(0x0a000002);
    sin.sin_port = htons(47808);
    bip_set_source_addr(&sin);
    bip_len = packet_len;

    pdu_len = datalink_receive(&received_src, PDUBuffer_BIP, sizeof(PDUBuffer_BIP), 0, BAC_IP);
    if (pdu_len == 0)
        return -1;
    npdu_handler(&received_src, PDUBuffer_BIP, pdu_len, BAC_IP);
    return 0;
}

static void enable_username_feature(void)
{
    memset(&Setting_Info, 0, sizeof(Setting_Info));
    memset(&Modbus, 0, sizeof(Modbus));
    Setting_Info.reg.en_username = 2;
    Modbus.en_username = 2;
    Modbus.ethernet_status = 4;
    Modbus.network_number = 0;
    ChangeFlash = 0;
    count_write_Flash = 0;
    flag_writing_code = 0;
}

static void seed_panel_account(void)
{
    memset(passwords, 0, sizeof(passwords));
    memcpy(passwords[0].name, "panel-user", 10);
    memcpy(passwords[0].password, k_panel_secret, sizeof(k_panel_secret));
    passwords[0].access_level = 5;
}

static void test_read_user_hides_account_secret(void)
{
    uint8_t payload[16];
    uint16_t entity = (uint16_t)sizeof(Password_point);

    enable_username_feature();
    seed_panel_account();
    memset(payload, 0, sizeof(payload));
    put_header(payload, USER_DATA_HEADER_LEN_LOCAL, READUSER_T3000, 0, 0, entity, 0);

    expect(deliver_confirmed_private_transfer(payload, USER_DATA_HEADER_LEN_LOCAL) == 0,
        "read-user datagram reaches the private-transfer handler");
    expect(!contains(bip_send_buf, (size_t)bip_send_len, k_panel_secret, sizeof(k_panel_secret)),
        "unauthenticated read-user reply does not contain the panel account secret");
    expect(memcmp(passwords[0].password, k_panel_secret, sizeof(k_panel_secret)) == 0,
        "unauthenticated read-user leaves the stored account secret in place");
}

static void test_read_email_hides_mailbox_secret(void)
{
    uint8_t payload[16];
    uint16_t entity = (uint16_t)sizeof(Str_Email_point);

    enable_username_feature();
    memset(&Email_Setting, 0, sizeof(Email_Setting));
    memcpy(Email_Setting.reg.password, k_mailbox_secret, sizeof(k_mailbox_secret));
    memcpy(Email_Setting.reg.user_name, "mailbox-user", 12);
    memset(payload, 0, sizeof(payload));
    put_header(payload, USER_DATA_HEADER_LEN_LOCAL, READ_EMAIL_ALARM, 0, 0, entity, 0);

    expect(deliver_confirmed_private_transfer(payload, USER_DATA_HEADER_LEN_LOCAL) == 0,
        "read-email datagram reaches the private-transfer handler");
    expect(!contains(bip_send_buf, (size_t)bip_send_len, k_mailbox_secret, sizeof(k_mailbox_secret)),
        "unauthenticated read-email reply does not contain the mailbox secret");
}

static void test_write_user_does_not_replace_account(void)
{
    uint8_t payload[sizeof(Password_point) + 16];
    Password_point before;
    uint16_t entity = (uint16_t)sizeof(Password_point);
    uint16_t total = (uint16_t)(USER_DATA_HEADER_LEN_LOCAL + entity);

    enable_username_feature();
    seed_panel_account();
    before = passwords[0];
    memset(payload, 0, sizeof(payload));
    put_header(payload, total, WRITEUSER_T3000, 0, 0, entity, 0);
    memcpy(payload + USER_DATA_HEADER_LEN_LOCAL, &before, entity);
    memcpy(payload + USER_DATA_HEADER_LEN_LOCAL + offsetof(Password_point, password),
        k_replacement_secret, sizeof(k_replacement_secret));

    expect(deliver_confirmed_private_transfer(payload, total) == 0,
        "write-user datagram reaches the private-transfer handler");
    expect(memcmp(&passwords[0], &before, sizeof(before)) == 0,
        "unauthenticated write-user does not replace the panel account");
    expect(ChangeFlash == 0,
        "unauthenticated write-user does not schedule a flash store");
}

static void test_write_email_does_not_replace_mailbox(void)
{
    uint8_t payload[sizeof(Str_Email_point) + 16];
    Str_Email_point before;
    uint16_t entity = (uint16_t)sizeof(Str_Email_point);
    uint16_t total = (uint16_t)(USER_DATA_HEADER_LEN_LOCAL + entity);
    uint8_t attack_mail[20];

    enable_username_feature();
    memset(&Email_Setting, 0, sizeof(Email_Setting));
    memcpy(Email_Setting.reg.password, k_mailbox_secret, sizeof(k_mailbox_secret));
    before = Email_Setting;
    memset(attack_mail, 0x5a, sizeof(attack_mail));
    memset(payload, 0, sizeof(payload));
    put_header(payload, total, WRITE_EMAIL_ALARM, 0, 0, entity, 0);
    memcpy(payload + USER_DATA_HEADER_LEN_LOCAL, &before, entity);
    memcpy(payload + USER_DATA_HEADER_LEN_LOCAL + offsetof(Str_Email_point, reg.password),
        attack_mail, sizeof(attack_mail));

    expect(deliver_confirmed_private_transfer(payload, total) == 0,
        "write-email datagram reaches the private-transfer handler");
    expect(memcmp(&Email_Setting, &before, sizeof(before)) == 0,
        "unauthenticated write-email does not replace mailbox settings");
    expect(ChangeFlash == 0,
        "unauthenticated write-email does not schedule a flash store");
}

static void test_write_program_code_does_not_replace_program(void)
{
    uint8_t payload[32];
    uint8_t before_code[4];
    uint16_t before_bytes;
    uint16_t entity = 4;
    uint16_t total = (uint16_t)(USER_DATA_HEADER_LEN_LOCAL + entity);

    enable_username_feature();
    memset(programs, 0, sizeof(programs));
    memset(prg_code, 0, sizeof(prg_code));
    memcpy(prg_code[0], k_program_mark, sizeof(k_program_mark));
    programs[0].bytes = 4;
    programs[0].on_off = 1;
    before_bytes = programs[0].bytes;
    memcpy(before_code, prg_code[0], sizeof(before_code));

    memset(payload, 0, sizeof(payload));
    put_header(payload, total, WRITEPROGRAMCODE_T3000, 0, 0, entity, 0);
    memcpy(payload + USER_DATA_HEADER_LEN_LOCAL, k_program_attack, sizeof(k_program_attack));

    expect(deliver_confirmed_private_transfer(payload, total) == 0,
        "write-program-code datagram reaches the private-transfer handler");
    expect(memcmp(prg_code[0], before_code, sizeof(before_code)) == 0,
        "unauthenticated write-program-code does not replace control program bytes");
    expect(programs[0].bytes == before_bytes && flag_writing_code == 0,
        "unauthenticated write-program-code does not retarget the running program");
    expect(ChangeFlash == 0,
        "unauthenticated write-program-code does not schedule a flash store");
}

static void test_write_program_record_does_not_replace_program(void)
{
    uint8_t payload[sizeof(Str_program_point) + 16];
    Str_program_point before;
    uint16_t entity = (uint16_t)sizeof(Str_program_point);
    uint16_t total = (uint16_t)(USER_DATA_HEADER_LEN_LOCAL + entity);

    enable_username_feature();
    memset(programs, 0, sizeof(programs));
    memcpy(programs[0].label, "keep-prg", 8);
    programs[0].bytes = 12;
    programs[0].on_off = 1;
    before = programs[0];

    memset(payload, 0, sizeof(payload));
    put_header(payload, total, WRITEPROGRAM_T3000, 0, 0, entity, 0);
    memcpy(payload + USER_DATA_HEADER_LEN_LOCAL, &before, entity);
    payload[USER_DATA_HEADER_LEN_LOCAL + offsetof(Str_program_point, on_off)] = 0;
    payload[USER_DATA_HEADER_LEN_LOCAL + offsetof(Str_program_point, bytes)] = 0;
    payload[USER_DATA_HEADER_LEN_LOCAL + offsetof(Str_program_point, bytes) + 1] = 0;

    expect(deliver_confirmed_private_transfer(payload, total) == 0,
        "write-program datagram reaches the private-transfer handler");
    expect(memcmp(&programs[0], &before, sizeof(before)) == 0,
        "unauthenticated write-program does not replace the control program record");
    expect(ChangeFlash == 0,
        "unauthenticated write-program does not schedule a flash store");
}

int main(void)
{
    printf("sizeof Password_point=%u Email=%u Program=%u\n",
        (unsigned)sizeof(Password_point),
        (unsigned)sizeof(Str_Email_point),
        (unsigned)sizeof(Str_program_point));
    test_read_user_hides_account_secret();
    test_read_email_hides_mailbox_secret();
    test_write_user_does_not_replace_account();
    test_write_email_does_not_replace_mailbox();
    test_write_program_code_does_not_replace_program();
    test_write_program_record_does_not_replace_program();
    if (g_failures) {
        fprintf(stderr, "%d assertion(s) failed\n", g_failures);
        return 1;
    }
    printf("all private-transfer authorization assertions passed\n");
    return 0;
}
