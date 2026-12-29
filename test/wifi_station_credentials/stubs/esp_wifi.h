#pragma once
/*
 * Fields the station setup writes. ssid[32] and password[64] match
 * wifi_sta_config_t in ESP-IDF 5.5.3 esp_wifi_types_generic.h. Scan and
 * BSSID fields that sit between password and pmf_cfg in that header are
 * omitted; main/wifi.c assigns ssid, password, and pmf_cfg by name.
 */
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_event.h"

typedef enum {
    WIFI_MODE_NULL = 0,
    WIFI_MODE_STA,
    WIFI_MODE_AP,
    WIFI_MODE_APSTA,
} wifi_mode_t;

typedef enum {
    WIFI_IF_STA = 0,
    WIFI_IF_AP,
} wifi_interface_t;

typedef struct {
    bool capable;
    bool required;
} wifi_pmf_config_t;

typedef struct {
    uint8_t ssid[32];
    uint8_t password[64];
    wifi_pmf_config_t pmf_cfg;
} wifi_sta_config_t;

typedef struct {
    uint8_t ssid[32];
    uint8_t password[64];
    uint8_t ssid_len;
    uint8_t channel;
    int authmode;
    uint8_t ssid_hidden;
    uint8_t max_connection;
    wifi_pmf_config_t pmf_cfg;
} wifi_ap_config_t;

typedef union {
    wifi_ap_config_t ap;
    wifi_sta_config_t sta;
} wifi_config_t;

typedef struct { int8_t rssi; } wifi_ap_record_t;
typedef struct { int dummy; } wifi_init_config_t;
#define WIFI_INIT_CONFIG_DEFAULT() ((wifi_init_config_t){0})

extern const char WIFI_EVENT[];
extern const char IP_EVENT[];
enum {
    WIFI_EVENT_STA_START = 2,
    WIFI_EVENT_STA_DISCONNECTED = 5,
    IP_EVENT_STA_GOT_IP = 0,
};

esp_err_t esp_wifi_init(const wifi_init_config_t *config);
esp_err_t esp_wifi_set_mode(wifi_mode_t mode);
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *conf);
esp_err_t esp_wifi_get_mode(wifi_mode_t *mode);
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_connect(void);
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap_info);
