#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_wifi.h"
#include "esp_http_server.h"

/* How wifi_init_sta's station wait ends. The product starts setup mode on timeout
 * and again when the disconnect handler has seen five failures. */
typedef enum {
    TEST_STA_TIMEOUT = 0,
    TEST_STA_FIVE_DISCONNECTS = 1,
} test_sta_outcome_t;

void test_reset_device(int device_id);
void test_set_sta_outcome(test_sta_outcome_t outcome);
int test_setup_ap_is_up(void);
wifi_auth_mode_t test_setup_ap_authmode(void);
/* Copies the passphrase hostapd installed for the setup AP. */
void test_setup_ap_join_secret(uint8_t *dst, size_t dst_len);
void test_clear_radio_state(void);
int test_sta_ssid(uint8_t *dst, size_t dst_len);
int test_restart_count(void);

/* Dispatch one request the way esp_http_server does: match method and path,
 * then call the handler. No credential check happens before the handler. */
esp_err_t test_dispatch_http(httpd_method_t method, const char *uri, const char *body);
int test_http_has_handler(httpd_method_t method, const char *uri);
void test_nvs_reset(void);
