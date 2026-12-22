#pragma once
#include "esp_netif.h"
typedef struct {
    esp_netif_ip_info_t ip_info;
} ip_event_got_ip_t;
#define esp_ip4_addr1(ipaddr) ((uint8_t)(((const esp_ip4_addr_t *)(ipaddr))->addr & 0xff))
#define esp_ip4_addr2(ipaddr) ((uint8_t)((((const esp_ip4_addr_t *)(ipaddr))->addr >> 8) & 0xff))
#define esp_ip4_addr3(ipaddr) ((uint8_t)((((const esp_ip4_addr_t *)(ipaddr))->addr >> 16) & 0xff))
#define esp_ip4_addr4(ipaddr) ((uint8_t)((((const esp_ip4_addr_t *)(ipaddr))->addr >> 24) & 0xff))
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(ipaddr) esp_ip4_addr1(ipaddr), esp_ip4_addr2(ipaddr), esp_ip4_addr3(ipaddr), esp_ip4_addr4(ipaddr)
#define IP4_ADDR(ipaddr, a, b, c, d) ((void)0)
#define IP_ADDR4(ipaddr, a, b, c, d) ((void)0)
enum { ESP_IPADDR_TYPE_V4 = 0 };
typedef struct {
    int type;
    union { esp_ip4_addr_t ip4; } u_addr;
} esp_ip_addr_t;
typedef struct { esp_ip_addr_t ip; } esp_netif_dns_info_t;
enum { ESP_NETIF_DNS_MAIN = 0, ESP_NETIF_DNS_BACKUP = 1, ESP_NETIF_DNS_FALLBACK = 2 };
esp_err_t esp_netif_set_dns_info(esp_netif_t netif, int type, esp_netif_dns_info_t *dns);
esp_netif_t esp_netif_get_handle_from_ifkey(const char *key);
