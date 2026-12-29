#pragma once
#include <stdint.h>
#include "esp_err.h"
typedef struct { uint32_t addr; } esp_ip4_addr_t;
typedef struct esp_netif_obj *esp_netif_t;
typedef struct {
    esp_ip4_addr_t ip;
    esp_ip4_addr_t netmask;
    esp_ip4_addr_t gw;
} esp_netif_ip_info_t;
esp_netif_t esp_netif_create_default_wifi_sta(void);
esp_err_t esp_netif_dhcpc_stop(esp_netif_t netif);
esp_err_t esp_netif_set_ip_info(esp_netif_t netif, const esp_netif_ip_info_t *info);
#define ESP_IP4TOADDR(a, b, c, d) \
    ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
