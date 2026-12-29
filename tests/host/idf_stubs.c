#include "test_platform.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "nvs.h"
#include "mdns.h"
#include "driver/uart.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

const char wifi_event_base[] = "WIFI_EVENT";
const char ip_event_base[] = "IP_EVENT";

int g_device_id = 1;
static uint32_t g_rng_seq;
static test_sta_outcome_t g_sta_outcome = TEST_STA_TIMEOUT;
static int g_restart_count;

static wifi_mode_t g_mode = WIFI_MODE_NULL;
static int g_wifi_started;
static wifi_ap_config_t g_ap_cfg;
static int g_ap_set;
static wifi_sta_config_t g_sta_cfg;
static int g_sta_set;
static wifi_auth_mode_t g_ap_auth;
/* Passphrase hostapd copies from the soft-AP profile. WIFI_PASSWORD_LEN_MAX is 65. */
static char g_ap_join_secret[65];
static int g_ap_secret_set;

static esp_event_handler_t g_wifi_handler;
static void *g_wifi_handler_arg;
static esp_event_handler_t g_ip_handler;
static void *g_ip_handler_arg;

static esp_netif_t *g_sta_netif;
static esp_netif_t *g_ap_netif;
static char g_sta_netif_obj;
static char g_ap_netif_obj;

static const char *g_http_body;
static size_t g_http_body_len;
static size_t g_http_body_off;

#define MAX_HANDLERS 8
static httpd_uri_t g_handlers[MAX_HANDLERS];
static int g_handler_count;
static int g_httpd_up;

#define NVS_SLOTS 32
#define NVS_BLOB 2048
typedef struct {
    int used;
    char key[48];
    uint8_t data[NVS_BLOB];
    size_t len;
} nvs_slot_t;

static nvs_slot_t g_nvs_committed[NVS_SLOTS];
static nvs_slot_t g_nvs_pending[NVS_SLOTS];
static int g_nvs_open;
static int g_nvs_dirty;
static nvs_open_mode_t g_nvs_mode;

void test_reset_device(int device_id)
{
    g_device_id = device_id;
    g_rng_seq = 0;
}

void test_set_sta_outcome(test_sta_outcome_t outcome)
{
    g_sta_outcome = outcome;
}

void test_clear_radio_state(void)
{
    g_mode = WIFI_MODE_NULL;
    g_wifi_started = 0;
    g_ap_set = 0;
    g_sta_set = 0;
    g_ap_secret_set = 0;
    g_ap_auth = WIFI_AUTH_OPEN;
    memset(&g_ap_cfg, 0, sizeof(g_ap_cfg));
    memset(&g_sta_cfg, 0, sizeof(g_sta_cfg));
    memset(g_ap_join_secret, 0, sizeof(g_ap_join_secret));
    g_wifi_handler = NULL;
    g_ip_handler = NULL;
    g_sta_netif = NULL;
    g_ap_netif = NULL;
}

int test_setup_ap_is_up(void)
{
    return g_ap_set && (g_mode == WIFI_MODE_AP || g_mode == WIFI_MODE_APSTA);
}

wifi_auth_mode_t test_setup_ap_authmode(void)
{
    return g_ap_auth;
}

void test_setup_ap_join_secret(uint8_t *dst, size_t dst_len)
{
    memset(dst, 0, dst_len);
    if (!g_ap_secret_set || dst_len == 0) {
        return;
    }
    size_t n = dst_len < sizeof(g_ap_join_secret) ? dst_len : sizeof(g_ap_join_secret);
    memcpy(dst, g_ap_join_secret, n);
}

int test_sta_ssid(uint8_t *dst, size_t dst_len)
{
    if (!g_sta_set || dst_len < 32) {
        return 0;
    }
    memcpy(dst, g_sta_cfg.ssid, 32);
    return 1;
}

int test_restart_count(void)
{
    return g_restart_count;
}

void test_nvs_reset(void)
{
    memset(g_nvs_committed, 0, sizeof(g_nvs_committed));
    memset(g_nvs_pending, 0, sizeof(g_nvs_pending));
    g_nvs_open = 0;
    g_nvs_dirty = 0;
}

static void device_mac(uint8_t mac[6])
{
    mac[0] = 0x02;
    mac[1] = 0x00;
    mac[2] = 0x00;
    mac[3] = (uint8_t)(g_device_id & 0xff);
    mac[4] = (uint8_t)((g_device_id >> 8) & 0xff);
    mac[5] = (uint8_t)(0x40 + (g_device_id & 0x3f));
}

uint32_t esp_random(void)
{
    g_rng_seq++;
    return 0xA5000000u ^ ((uint32_t)g_device_id * 0x01000193u) ^ (g_rng_seq * 0x9E3779B9u);
}

void esp_fill_random(void *buf, size_t len)
{
    uint8_t *p = buf;
    for (size_t i = 0; i < len; i++) {
        p[i] = (uint8_t)esp_random();
    }
}

esp_err_t esp_efuse_mac_get_default(uint8_t *mac)
{
    if (!mac) return ESP_ERR_INVALID_ARG;
    device_mac(mac);
    return ESP_OK;
}

esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type)
{
    (void)type;
    return esp_efuse_mac_get_default(mac);
}

esp_err_t esp_base_mac_addr_get(uint8_t *mac)
{
    return esp_efuse_mac_get_default(mac);
}

esp_err_t esp_base_mac_addr_set(const uint8_t *mac)
{
    (void)mac;
    return ESP_OK;
}

esp_err_t esp_wifi_get_mac(wifi_interface_t ifx, uint8_t mac[6])
{
    (void)ifx;
    return esp_efuse_mac_get_default(mac);
}

void esp_restart(void)
{
    g_restart_count++;
}

void vTaskDelay(TickType_t ticks)
{
    (void)ticks;
}

EventGroupHandle_t xEventGroupCreate(void)
{
    return (EventGroupHandle_t)malloc(4);
}

EventBits_t xEventGroupClearBits(EventGroupHandle_t group, EventBits_t bits)
{
    (void)group;
    (void)bits;
    return 0;
}

EventBits_t xEventGroupSetBits(EventGroupHandle_t group, EventBits_t bits)
{
    (void)group;
    return bits;
}

EventBits_t xEventGroupWaitBits(EventGroupHandle_t group, EventBits_t bits,
                                 BaseType_t clear_on_exit, BaseType_t wait_for_all,
                                 TickType_t ticks)
{
    (void)group;
    (void)bits;
    (void)clear_on_exit;
    (void)wait_for_all;
    (void)ticks;
    /* Disconnect events are delivered while wifi_init_sta is waiting.
     * Five failures return the connected bit afterwards so the wait's timeout
     * branch is not what brings the setup AP up. A timeout returns no bits,
     * which is the branch that starts setup mode when no IP arrives. */
    if (g_sta_outcome == TEST_STA_FIVE_DISCONNECTS && g_wifi_handler) {
        for (int i = 0; i < 5; i++) {
            g_wifi_handler(g_wifi_handler_arg, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, NULL);
        }
        return BIT0;
    }
    return 0;
}

SemaphoreHandle_t xSemaphoreCreateCounting(UBaseType_t max, UBaseType_t initial)
{
    (void)max;
    (void)initial;
    return (SemaphoreHandle_t)malloc(4);
}

BaseType_t xTaskCreate(void (*fn)(void *), const char *name, uint32_t stack,
                       void *arg, UBaseType_t prio, TaskHandle_t *out)
{
    (void)fn;
    (void)name;
    (void)stack;
    (void)arg;
    (void)prio;
    if (out) *out = NULL;
    return pdPASS;
}

esp_err_t esp_event_loop_create_default(void)
{
    return ESP_OK;
}

esp_err_t esp_event_handler_register(esp_event_base_t event_base, int32_t event_id,
                                     esp_event_handler_t event_handler, void *event_handler_arg)
{
    (void)event_id;
    if (event_base == WIFI_EVENT) {
        g_wifi_handler = event_handler;
        g_wifi_handler_arg = event_handler_arg;
    } else if (event_base == IP_EVENT) {
        g_ip_handler = event_handler;
        g_ip_handler_arg = event_handler_arg;
    }
    return ESP_OK;
}

esp_err_t esp_wifi_init(const wifi_init_config_t *config)
{
    (void)config;
    return ESP_OK;
}

esp_err_t esp_wifi_get_mode(wifi_mode_t *mode)
{
    if (!mode) return ESP_ERR_INVALID_ARG;
    *mode = g_mode;
    return ESP_OK;
}

esp_err_t esp_wifi_set_mode(wifi_mode_t mode)
{
    g_mode = mode;
    return ESP_OK;
}

esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *conf)
{
    if (!conf) return ESP_ERR_INVALID_ARG;
    if (interface == WIFI_IF_AP) {
        g_ap_cfg = conf->ap;
        g_ap_set = 1;
        g_ap_auth = conf->ap.authmode;
        /* esp_wifi_set_config stores this as the soft-AP profile password
         * (esp_wifi.h, ESP-IDF 5.5.3). esp_hostap.c then copies that profile
         * password into hostapd's wpa_passphrase with snprintf of at most
         * WIFI_PASSWORD_LEN_MAX (65) bytes and forces a trailing NUL. */
        char profile[65];
        memcpy(profile, conf->ap.password, 64);
        profile[64] = '\0';
        snprintf(g_ap_join_secret, 65, "%s", profile);
        g_ap_join_secret[64] = '\0';
        g_ap_secret_set = 1;
    } else if (interface == WIFI_IF_STA) {
        g_sta_cfg = conf->sta;
        g_sta_set = 1;
    }
    return ESP_OK;
}

esp_err_t esp_wifi_get_config(wifi_interface_t interface, wifi_config_t *conf)
{
    if (!conf) return ESP_ERR_INVALID_ARG;
    memset(conf, 0, sizeof(*conf));
    if (interface == WIFI_IF_AP && g_ap_set) {
        conf->ap = g_ap_cfg;
        return ESP_OK;
    }
    if (interface == WIFI_IF_STA && g_sta_set) {
        conf->sta = g_sta_cfg;
        return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

esp_err_t esp_wifi_start(void)
{
    g_wifi_started = 1;
    if (g_wifi_handler) {
        g_wifi_handler(g_wifi_handler_arg, WIFI_EVENT, WIFI_EVENT_STA_START, NULL);
    }
    return ESP_OK;
}

esp_err_t esp_wifi_connect(void)
{
    return ESP_OK;
}

esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block)
{
    (void)config;
    (void)block;
    return ESP_OK;
}

esp_err_t esp_wifi_scan_get_ap_num(uint16_t *number)
{
    if (number) *number = 0;
    return ESP_OK;
}

esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records)
{
    (void)ap_records;
    if (number) *number = 0;
    return ESP_OK;
}

esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap_info)
{
    (void)ap_info;
    return ESP_FAIL;
}

esp_err_t esp_netif_init(void) { return ESP_OK; }

esp_netif_t *esp_netif_create_default_wifi_sta(void)
{
    g_sta_netif = (esp_netif_t *)&g_sta_netif_obj;
    return g_sta_netif;
}

esp_netif_t *esp_netif_create_default_wifi_ap(void)
{
    g_ap_netif = (esp_netif_t *)&g_ap_netif_obj;
    return g_ap_netif;
}

esp_netif_t *esp_netif_get_handle_from_ifkey(const char *ifkey)
{
    if (ifkey && strcmp(ifkey, "WIFI_AP_DEF") == 0) return g_ap_netif;
    if (ifkey && strcmp(ifkey, "WIFI_STA_DEF") == 0) return g_sta_netif;
    return NULL;
}

esp_err_t esp_netif_dhcpc_stop(esp_netif_t *esp_netif)
{
    (void)esp_netif;
    return ESP_OK;
}

esp_err_t esp_netif_set_ip_info(esp_netif_t *esp_netif, const esp_netif_ip_info_t *info)
{
    (void)esp_netif;
    (void)info;
    return ESP_OK;
}

esp_err_t esp_netif_set_dns_info(esp_netif_t *esp_netif, esp_netif_dns_type_t type,
                                 const esp_netif_dns_info_t *dns)
{
    (void)esp_netif;
    (void)type;
    (void)dns;
    return ESP_OK;
}

esp_err_t mdns_init(void) { return ESP_OK; }
esp_err_t mdns_hostname_set(const char *hostname) { (void)hostname; return ESP_OK; }
esp_err_t mdns_instance_name_set(const char *instance) { (void)instance; return ESP_OK; }
esp_err_t mdns_service_add(const char *instance, const char *service, const char *proto,
                           uint16_t port, void *txt, size_t num_items)
{
    (void)instance; (void)service; (void)proto; (void)port; (void)txt; (void)num_items;
    return ESP_OK;
}

static void clear_handlers(void)
{
    for (int i = 0; i < g_handler_count; i++) {
        free((void *)g_handlers[i].uri);
        g_handlers[i].uri = NULL;
        g_handlers[i].handler = NULL;
    }
    g_handler_count = 0;
}

esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config)
{
    (void)config;
    if (!handle) return ESP_ERR_INVALID_ARG;
    *handle = (httpd_handle_t)1;
    g_httpd_up = 1;
    return ESP_OK;
}

esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri_handler)
{
    (void)handle;
    if (!uri_handler || !uri_handler->uri || g_handler_count >= MAX_HANDLERS) {
        return ESP_ERR_NO_MEM;
    }
    /* httpd_uri.c copies uri, method, handler, and user_ctx. It does not
     * attach an authenticator. */
    g_handlers[g_handler_count].uri = strdup(uri_handler->uri);
    g_handlers[g_handler_count].method = uri_handler->method;
    g_handlers[g_handler_count].handler = uri_handler->handler;
    g_handlers[g_handler_count].user_ctx = uri_handler->user_ctx;
    g_handler_count++;
    return ESP_OK;
}

esp_err_t httpd_stop(httpd_handle_t handle)
{
    (void)handle;
    clear_handlers();
    g_httpd_up = 0;
    return ESP_OK;
}

int test_http_has_handler(httpd_method_t method, const char *uri)
{
    for (int i = 0; i < g_handler_count; i++) {
        if (g_handlers[i].method == method && g_handlers[i].uri &&
            strcmp(g_handlers[i].uri, uri) == 0) {
            return 1;
        }
    }
    return 0;
}

esp_err_t test_dispatch_http(httpd_method_t method, const char *uri, const char *body)
{
    httpd_uri_t *found = NULL;
    size_t uri_len = strlen(uri);
    for (int i = 0; i < g_handler_count; i++) {
        if (!g_handlers[i].uri) continue;
        /* httpd_uri_match_simple: equal length and strncmp. */
        if (strlen(g_handlers[i].uri) == uri_len &&
            strncmp(g_handlers[i].uri, uri, uri_len) == 0 &&
            (g_handlers[i].method == method || g_handlers[i].method == HTTP_ANY)) {
            found = &g_handlers[i];
            break;
        }
    }
    if (!found || !found->handler) return ESP_ERR_NOT_FOUND;

    g_http_body = body ? body : "";
    g_http_body_len = strlen(g_http_body);
    g_http_body_off = 0;

    httpd_req_t req;
    memset(&req, 0, sizeof(req));
    req.method = method;
    req.uri = uri;
    req.content_len = g_http_body_len;
    req.user_ctx = found->user_ctx;
    /* httpd_uri invokes the handler here with no authorization check. */
    return found->handler(&req);
}

int httpd_req_recv(httpd_req_t *r, char *buf, size_t buf_len)
{
    (void)r;
    if (!buf) return -1;
    size_t left = g_http_body_len - g_http_body_off;
    if (buf_len > left) buf_len = left;
    if (buf_len == 0) return 0;
    memcpy(buf, g_http_body + g_http_body_off, buf_len);
    g_http_body_off += buf_len;
    return (int)buf_len;
}

esp_err_t httpd_resp_send(httpd_req_t *r, const char *buf, ssize_t buf_len)
{
    (void)r; (void)buf; (void)buf_len;
    return ESP_OK;
}
esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *str)
{
    (void)r; (void)str;
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type)
{
    (void)r; (void)type;
    return ESP_OK;
}
esp_err_t httpd_resp_send_500(httpd_req_t *r)
{
    (void)r;
    return ESP_OK;
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t val_size)
{
    (void)r; (void)field; (void)val; (void)val_size;
    /* The requests in these tests carry no headers. */
    return ESP_ERR_NOT_FOUND;
}

static nvs_slot_t *nvs_find(nvs_slot_t *table, const char *key, int create)
{
    nvs_slot_t *free_slot = NULL;
    for (int i = 0; i < NVS_SLOTS; i++) {
        if (table[i].used && strcmp(table[i].key, key) == 0) return &table[i];
        if (!table[i].used && !free_slot) free_slot = &table[i];
    }
    if (!create || !free_slot) return NULL;
    memset(free_slot, 0, sizeof(*free_slot));
    free_slot->used = 1;
    snprintf(free_slot->key, sizeof(free_slot->key), "%s", key);
    return free_slot;
}

esp_err_t nvs_open(const char *namespace_name, nvs_open_mode_t open_mode, nvs_handle_t *out_handle)
{
    (void)namespace_name;
    if (!out_handle) return ESP_ERR_INVALID_ARG;
    memcpy(g_nvs_pending, g_nvs_committed, sizeof(g_nvs_pending));
    g_nvs_open = 1;
    g_nvs_dirty = 0;
    g_nvs_mode = open_mode;
    *out_handle = 1;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    (void)handle;
    g_nvs_open = 0;
    g_nvs_dirty = 0;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    (void)handle;
    if (!g_nvs_open) return ESP_ERR_NVS_INVALID_HANDLE;
    if (g_nvs_mode == NVS_READONLY) return ESP_ERR_NVS_READ_ONLY;
    memcpy(g_nvs_committed, g_nvs_pending, sizeof(g_nvs_committed));
    g_nvs_dirty = 0;
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length)
{
    (void)handle;
    if (!g_nvs_open) return ESP_ERR_NVS_INVALID_HANDLE;
    if (g_nvs_mode == NVS_READONLY) return ESP_ERR_NVS_READ_ONLY;
    if (!key || !value || length > NVS_BLOB) return ESP_ERR_INVALID_SIZE;
    nvs_slot_t *slot = nvs_find(g_nvs_pending, key, 1);
    if (!slot) return ESP_ERR_NO_MEM;
    memcpy(slot->data, value, length);
    slot->len = length;
    g_nvs_dirty = 1;
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out_value, size_t *length)
{
    (void)handle;
    if (!g_nvs_open || !length) return ESP_ERR_NVS_INVALID_HANDLE;
    nvs_slot_t *slot = nvs_find(g_nvs_committed, key, 0);
    if (!slot) return ESP_ERR_NVS_NOT_FOUND;
    if (out_value) {
        if (*length < slot->len) return ESP_ERR_NVS_INVALID_LENGTH;
        memcpy(out_value, slot->data, slot->len);
    }
    *length = slot->len;
    return ESP_OK;
}

esp_err_t nvs_set_str(nvs_handle_t handle, const char *key, const char *value)
{
    if (!value) return ESP_ERR_INVALID_ARG;
    return nvs_set_blob(handle, key, value, strlen(value) + 1);
}

esp_err_t nvs_get_str(nvs_handle_t handle, const char *key, char *out_value, size_t *length)
{
    return nvs_get_blob(handle, key, out_value, length);
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    return nvs_set_blob(handle, key, &value, 1);
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *out_value)
{
    size_t len = 1;
    return nvs_get_blob(handle, key, out_value, &len);
}

esp_err_t nvs_flash_init(void) { return ESP_OK; }

int uart_write_bytes(int uart_num, const char *src, size_t size)
{
    (void)uart_num; (void)src;
    return (int)size;
}

const char *esp_err_to_name(esp_err_t code)
{
    (void)code;
    return "ESP_ERR";
}
