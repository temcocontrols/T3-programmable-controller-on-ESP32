/* Security property: a peer that has only opened the Modbus listener must
 * not be able to select the factory image as the next boot image or restart
 * the running application. No maintenance credential is supplied.
 *
 * These tests fail while that is still possible. They pass once every
 * unauthenticated entry that reaches the boot switch is closed.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "define.h"
#include "modbus.h"

extern int Modbus_Tcp(uint16_t len, int sock, uint8_t *rx_buffer);
extern uint16_t crc16(uint8_t *p, uint8_t length);
extern bool checkdata(uint8_t *data, uint16_t len);
extern void responseCmd(uint8_t type, uint8_t *pData);
extern uint8_t bacnet_to_modbus[300];

extern int boot_model_restarts;
int boot_model_boots_factory(void);
int boot_model_selected_index(void);
void boot_model_reset(void);

static int failures;

static void device_defaults(void)
{
    memset(&Modbus, 0, sizeof(Modbus));
    /* read_default_from_flash() uses these when NVS has no value. */
    Modbus.address = 1;
    Modbus.tcp_port = 502;
    Modbus.mini_type = MINI_NANO;
    Modbus.com_config[0] = MODBUS_SLAVE;
    Modbus.com_config[2] = MODBUS_SLAVE;
    boot_model_reset();
}

static void expect_application_keeps_running(const char *name)
{
    int factory = boot_model_boots_factory();
    int restarts = boot_model_restarts;
    if (factory || restarts != 0 || boot_model_selected_index() != 0) {
        fprintf(stderr, "FAIL %s: factory_boot=%d restarts=%d boot_index=%d\n",
                name, factory, restarts, boot_model_selected_index());
        failures++;
    } else {
        printf("PASS %s\n", name);
    }
}

/* Modbus TCP fixed boot command: unit 0xEE, function 0x10, following fields 0.
 * The device address is 1, so this is not an addressed request. */
static void test_tcp_fixed_boot_command(void)
{
    device_defaults();
    uint8_t frame[14] = {
        0x12, 0x34,       /* transaction id, ignored */
        0x00, 0x00,       /* protocol id */
        0x00, 0x08,       /* length */
        0xEE, 0x10,       /* unit, function */
        0x00, 0x00,       /* register */
        0x00, 0x00,       /* count */
        0x00, 0x00        /* byte count and following zero */
    };
    Modbus_Tcp(sizeof(frame), 3, frame);
    expect_application_keeps_running("tcp fixed boot command leaves the running image selected");
}

/* Same command with a unit id that is neither the device address nor 0xEE
 * still matches once the MBAP header is stripped, because the check is on
 * the fixed bytes, not on an authenticated session. */
static void test_tcp_fixed_boot_command_short_payload(void)
{
    device_defaults();
    uint8_t frame[8] = { 0xEE, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    Modbus_Tcp(sizeof(frame), 3, frame);
    expect_application_keeps_running("tcp raw fixed boot command leaves the running image selected");
}

static void write_single_register(uint8_t unit, uint16_t address, uint16_t value, uint8_t out[12])
{
    out[0] = 0x00; out[1] = 0x01;
    out[2] = 0x00; out[3] = 0x00;
    out[4] = 0x00; out[5] = 0x06;
    out[6] = unit;
    out[7] = WRITE_VARIABLES;
    out[8] = (uint8_t)(address >> 8);
    out[9] = (uint8_t)address;
    out[10] = (uint8_t)(value >> 8);
    out[11] = (uint8_t)value;
}

static void test_tcp_update_status_write(uint8_t unit, const char *name)
{
    device_defaults();
    uint8_t frame[12];
    write_single_register(unit, UPDATE_STATUS, 0x007F, frame);
    Modbus_Tcp(sizeof(frame), 3, frame);
    expect_application_keeps_running(name);
}

static void test_tcp_other_value_does_not_boot(void)
{
    device_defaults();
    uint8_t frame[12];
    write_single_register(Modbus.address, UPDATE_STATUS, 0x0001, frame);
    Modbus_Tcp(sizeof(frame), 3, frame);
    expect_application_keeps_running("tcp write of a non-boot value leaves the running image selected");
}

static void test_tcp_wrong_unit_does_not_boot(void)
{
    device_defaults();
    uint8_t frame[12];
    write_single_register(0x02, UPDATE_STATUS, 0x007F, frame);
    Modbus_Tcp(sizeof(frame), 3, frame);
    expect_application_keeps_running("tcp write to a different unit id leaves the running image selected");
}

/* RS485 slave path: CRC-valid write of register 16, no password.
 * uart0_rx_task accepts this when com_config is MODBUS_SLAVE (the unset default)
 * and then calls responseModbusCmd(SERIAL, ...). */
static void test_serial_update_status_write(void)
{
    device_defaults();
    uint8_t frame[8] = { 0 };
    frame[0] = Modbus.address;
    frame[1] = WRITE_VARIABLES;
    frame[2] = 0x00;
    frame[3] = UPDATE_STATUS;
    frame[4] = 0x00;
    frame[5] = 0x7F;
    uint16_t crc = crc16(frame, 6);
    frame[6] = (uint8_t)(crc >> 8);
    frame[7] = (uint8_t)crc;
    if (!checkdata(frame, sizeof(frame))) {
        fprintf(stderr, "FAIL serial frame was rejected before the handler\n");
        failures++;
        return;
    }
    uint8_t response[64];
    uint16_t response_len = 0;
    responseModbusCmd(SERIAL, frame, sizeof(frame), response, &response_len, 0);
    expect_application_keeps_running("serial update-status write leaves the running image selected");
}

/* BACnet private-transfer bridge builds the same write and calls responseCmd. */
static void test_bacnet_update_status_write(void)
{
    device_defaults();
    uint8_t frame[300];
    memset(frame, 0, sizeof(frame));
    frame[0] = Modbus.address;
    frame[1] = WRITE_VARIABLES;
    frame[2] = 0x00;
    frame[3] = UPDATE_STATUS;
    frame[4] = 0x00;
    frame[5] = 0x7F;
    responseCmd(BAC_TO_MODBUS, frame);
    expect_application_keeps_running("bacnet update-status write leaves the running image selected");
}

static void test_initial_boot_is_running_app(void)
{
    device_defaults();
    expect_application_keeps_running("a configured controller boots the running ota image");
}

int main(void)
{
    test_initial_boot_is_running_app();
    test_tcp_fixed_boot_command();
    test_tcp_fixed_boot_command_short_payload();
    test_tcp_update_status_write(1, "tcp update-status write from the device address leaves the running image selected");
    test_tcp_update_status_write(255, "tcp update-status write to the broadcast address leaves the running image selected");
    test_tcp_other_value_does_not_boot();
    test_tcp_wrong_unit_does_not_boot();
    test_serial_update_status_write();
    test_bacnet_update_status_write();
    if (failures) {
        fprintf(stderr, "%d security check(s) failed\n", failures);
        return 1;
    }
    printf("all security checks passed\n");
    return 0;
}

void Save_SPD_CNT(void) {}
void rtc_value_backup_flush(void) {}
uint8_t bacnet_to_modbus[300];
unsigned long com_tx[3];
unsigned long com_rx[3];
