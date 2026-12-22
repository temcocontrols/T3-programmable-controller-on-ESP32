#pragma once
#include <stdint.h>

typedef struct {
    uint32_t addr;
} esp_ip4_addr_t;

#define ESP_IP4TOADDR(a, b, c, d) \
    ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

static inline uint8_t esp_ip4_addr1(const esp_ip4_addr_t *ip) { return (uint8_t)(ip->addr & 0xff); }
static inline uint8_t esp_ip4_addr2(const esp_ip4_addr_t *ip) { return (uint8_t)((ip->addr >> 8) & 0xff); }
static inline uint8_t esp_ip4_addr3(const esp_ip4_addr_t *ip) { return (uint8_t)((ip->addr >> 16) & 0xff); }
static inline uint8_t esp_ip4_addr4(const esp_ip4_addr_t *ip) { return (uint8_t)((ip->addr >> 24) & 0xff); }

#define IPSTR "%u.%u.%u.%u"
#define IP2STR(ip) (unsigned)((ip)->addr & 0xff), (unsigned)(((ip)->addr >> 8) & 0xff), \
                   (unsigned)(((ip)->addr >> 16) & 0xff), (unsigned)(((ip)->addr >> 24) & 0xff)

typedef struct {
    esp_ip4_addr_t ip;
    int type;
} ip_addr_t;

#define IP_ADDR4(ipaddr, a, b, c, d) do { (ipaddr)->ip.addr = ESP_IP4TOADDR((a), (b), (c), (d)); (ipaddr)->type = 0; } while (0)
#define IP4_ADDR(ipaddr, a, b, c, d) IP_ADDR4((ipaddr), (a), (b), (c), (d))
