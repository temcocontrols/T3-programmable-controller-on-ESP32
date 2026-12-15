/* Identity helpers the reply path calls. Bodies match the firmware. */
#include <stdint.h>
#include "define.h"

/* STR_SSID layout from main/wifi.h. esp_wifi.h is not part of this path. */
typedef struct {
    uint8_t MANUEL_EN;
    uint8_t IP_Auto_Manual;
    uint16_t modbus_port;
    uint16_t bacnet_port;
    uint8_t IP_Wifi_Status;
    uint8_t rev;
    uint8_t reserved[2];
    char name[64];
    char password[32];
    uint8_t ip_addr[4];
    uint8_t net_mask[4];
    uint8_t getway[4];
    uint8_t mac_addr[6];
    int8_t rssi;
} STR_SSID;

STR_SSID SSID_Info;
STR_MODBUS Modbus;

/* main/tcp_server.c get_ip_addr */
uint32_t get_ip_addr(void)
{
    if (Modbus.ethernet_status == 4) {
        return ((uint32_t)Modbus.ip_addr[3] << 24) +
            ((uint32_t)Modbus.ip_addr[2] << 16) +
            ((uint16_t)Modbus.ip_addr[1] << 8) + Modbus.ip_addr[0];
    } else {
        return ((uint32_t)SSID_Info.ip_addr[3] << 24) +
            ((uint32_t)SSID_Info.ip_addr[2] << 16) +
            ((uint16_t)SSID_Info.ip_addr[1] << 8) + SSID_Info.ip_addr[0];
    }
}

/* temco_bacnet/private/user_data.c get_network_number */
uint16_t get_network_number(void)
{
    return Modbus.network_number;
}

extern uint16_t bip_len;
uint16_t Get_bip_len(void)
{
    return bip_len;
}
