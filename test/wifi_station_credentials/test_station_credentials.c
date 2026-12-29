#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "freertos/FreeRTOS.h"
#include "wifi.h"
#include "modbus.h"
#include "define.h"
#include "flash.h"

unsigned short int Test[50];
STR_Task_Test task_test;
SemaphoreHandle_t CountHandle;
EventGroupHandle_t network_EventHandle;
uint8 reg_num;
uint32 multicast_addr;
const char WIFI_EVENT[] = "WIFI_EVENT";
const char IP_EVENT[] = "IP_EVENT";

static wifi_config_t applied_sta;
static int set_config_calls;
static int softap_starts;
static int reboots;
static int saved_blocks;

static int failures;

static void expect(int cond, const char *name)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", name);
        failures++;
    } else {
        printf("PASS %s\n", name);
    }
}

static int all_zero(const void *p, size_t n)
{
    const unsigned char *b = p;
    for (size_t i = 0; i < n; i++) {
        if (b[i] != 0) return 0;
    }
    return 1;
}

EventGroupHandle_t xEventGroupCreate(void) { return (EventGroupHandle_t)1; }
EventBits_t xEventGroupWaitBits(EventGroupHandle_t group, EventBits_t bits, BaseType_t clear, BaseType_t wait_all, TickType_t ticks)
{
    (void)group; (void)bits; (void)clear; (void)wait_all; (void)ticks;
    return 0;
}
EventBits_t xEventGroupSetBits(EventGroupHandle_t group, EventBits_t bits) { (void)group; return bits; }
EventBits_t xEventGroupClearBits(EventGroupHandle_t group, EventBits_t bits) { (void)group; (void)bits; return 0; }
SemaphoreHandle_t xSemaphoreCreateCounting(UBaseType_t max, UBaseType_t initial)
{
    (void)max; (void)initial;
    return (SemaphoreHandle_t)1;
}
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return (SemaphoreHandle_t)1; }
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks) { (void)mutex; (void)ticks; return pdTRUE; }
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex) { (void)mutex; return pdTRUE; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
BaseType_t xTaskCreate(void (*task)(void *), const char *name, unsigned stack, void *arg, unsigned priority, TaskHandle_t *handle)
{
    (void)task; (void)name; (void)stack; (void)arg; (void)priority; (void)handle;
    return pdPASS;
}
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks) { (void)queue; (void)item; (void)ticks; return pdFALSE; }
BaseType_t xQueuePeek(QueueHandle_t queue, void *item, TickType_t ticks) { (void)queue; (void)item; (void)ticks; return pdFALSE; }
void xQueueReset(QueueHandle_t queue) { (void)queue; }

esp_err_t esp_event_loop_create_default(void) { return ESP_OK; }
esp_err_t esp_event_handler_register(esp_event_base_t event_base, int32_t event_id, esp_event_handler_t event_handler, void *event_handler_arg)
{
    (void)event_base; (void)event_id; (void)event_handler; (void)event_handler_arg;
    return ESP_OK;
}
esp_netif_t esp_netif_create_default_wifi_sta(void) { return (esp_netif_t)1; }
esp_err_t esp_netif_dhcpc_stop(esp_netif_t netif) { (void)netif; return ESP_OK; }
esp_err_t esp_netif_set_ip_info(esp_netif_t netif, const esp_netif_ip_info_t *info) { (void)netif; (void)info; return ESP_OK; }
esp_err_t esp_netif_set_dns_info(esp_netif_t netif, int type, esp_netif_dns_info_t *dns) { (void)netif; (void)type; (void)dns; return ESP_OK; }
esp_netif_t esp_netif_get_handle_from_ifkey(const char *key) { (void)key; return (esp_netif_t)1; }

esp_err_t esp_wifi_init(const wifi_init_config_t *config) { (void)config; return ESP_OK; }
esp_err_t esp_wifi_set_mode(wifi_mode_t mode) { (void)mode; return ESP_OK; }
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *conf)
{
    if (interface == WIFI_IF_STA && conf) {
        applied_sta = *conf;
        set_config_calls++;
    }
    return ESP_OK;
}
esp_err_t esp_wifi_get_mode(wifi_mode_t *mode) { if (mode) *mode = WIFI_MODE_STA; return ESP_OK; }
esp_err_t esp_wifi_start(void) { return ESP_OK; }
esp_err_t esp_wifi_connect(void) { return ESP_OK; }
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap_info) { (void)ap_info; return ESP_FAIL; }
const char *esp_err_to_name(esp_err_t code) { (void)code; return "err"; }

void init_mdns_service(void) {}
esp_err_t wifi_start_softap(void) { softap_starts++; return ESP_OK; }
esp_err_t wifi_web_server_start(void) { return ESP_OK; }
void wifi_web_server_stop(void) {}
esp_err_t save_block(uint8_t key) { (void)key; saved_blocks++; return ESP_OK; }
void esp_retboot(void) { reboots++; }

static void reset_device(void)
{
    memset(&SSID_Info, 0, sizeof(SSID_Info));
    memset(&Modbus, 0, sizeof(Modbus));
    memset(&applied_sta, 0, sizeof(applied_sta));
    set_config_calls = 0;
    softap_starts = 0;
    reboots = 0;
    saved_blocks = 0;
    Modbus.address = 1;
}

static void modbus_tcp_write_register(uint8_t unit, uint16_t reg, uint16_t value)
{
    uint8_t req[12] = {
        0x00, 0x01, 0x00, 0x00, 0x00, 0x06,
        unit, 0x06,
        (uint8_t)(reg >> 8), (uint8_t)reg,
        (uint8_t)(value >> 8), (uint8_t)value
    };
    uint8_t res[64];
    uint16_t res_len = 0;
    responseModbusCmd(WIFI, req, sizeof(req), res, &res_len, 0);
}

static int modbus_tcp_read_is_blank(uint8_t unit, uint16_t reg, uint16_t count)
{
    uint8_t req[12] = {
        0x00, 0x02, 0x00, 0x00, 0x00, 0x06,
        unit, 0x03,
        (uint8_t)(reg >> 8), (uint8_t)reg,
        (uint8_t)(count >> 8), (uint8_t)count
    };
    uint8_t res[256];
    uint16_t res_len = 0;
    memset(res, 0xA5, sizeof(res));
    responseModbusCmd(WIFI, req, sizeof(req), res, &res_len, 0);
    if (res_len < 9 || res[7] != 0x03 || res[8] != (uint8_t)(count * 2)) {
        fprintf(stderr, "modbus read shape reg=%u len=%u func=%u nbytes=%u\n",
                reg, res_len, res_len > 7 ? res[7] : 0, res_len > 8 ? res[8] : 0);
        return 0;
    }
    return all_zero(res + 9, count * 2);
}

/* Station mode on, stored name empty: setup must not install a passphrase. */
static void test_empty_station_does_not_install_builtin_passphrase(void)
{
    reset_device();
    SSID_Info.MANUEL_EN = 1;
    wifi_init_sta();
    expect(set_config_calls == 1, "empty_station_applied_sta_config");
    expect(all_zero(SSID_Info.name, sizeof(SSID_Info.name)), "empty_station_name_stays_unprovisioned");
    expect(all_zero(SSID_Info.password, sizeof(SSID_Info.password)), "empty_station_passphrase_stays_unprovisioned");
    expect(all_zero(applied_sta.sta.ssid, sizeof(applied_sta.sta.ssid)), "empty_station_driver_ssid_unprovisioned");
    expect(all_zero(applied_sta.sta.password, sizeof(applied_sta.sta.password)), "empty_station_driver_passphrase_unprovisioned");
    expect(modbus_tcp_read_is_blank(0xFF, MODBUS_WIFI_SSID_START, 32), "unauth_modbus_ssid_blank");
    expect(modbus_tcp_read_is_blank(0xFF, MODBUS_WIFI_PASS_START, 16), "unauth_modbus_passphrase_blank");
    expect(modbus_tcp_read_is_blank(Modbus.address, MODBUS_WIFI_PASS_START, 16), "addressed_modbus_passphrase_blank");
}

/* Factory image: unauthenticated Modbus enables station mode, then boot runs setup. */
static void test_unauth_enable_then_boot_does_not_install_builtin_passphrase(void)
{
    reset_device();
    modbus_tcp_write_register(0xFF, MODBUS_WIFI_SSID_MANUAL_EN, 1);
    expect(SSID_Info.MANUEL_EN == 1, "unauth_write_enables_station");
    expect(reboots == 1, "enable_requests_reboot");
    expect(all_zero(SSID_Info.name, sizeof(SSID_Info.name)), "enable_does_not_plant_name");
    expect(all_zero(SSID_Info.password, sizeof(SSID_Info.password)), "enable_does_not_plant_passphrase");
    wifi_init_sta();
    expect(all_zero(SSID_Info.password, sizeof(SSID_Info.password)), "boot_after_enable_passphrase_unprovisioned");
    expect(all_zero(applied_sta.sta.password, sizeof(applied_sta.sta.password)), "boot_after_enable_driver_passphrase_unprovisioned");
    expect(modbus_tcp_read_is_blank(0xFF, MODBUS_WIFI_PASS_START, 16), "boot_after_enable_modbus_passphrase_blank");
}

/* An operator-supplied name and passphrase must be the ones given to the driver. */
static void test_operator_passphrase_is_not_replaced(void)
{
    static const char name[] = "operator-net";
    static const char pass[] = "operator-secret";
    reset_device();
    SSID_Info.MANUEL_EN = 1;
    memcpy(SSID_Info.name, name, sizeof(name));
    memcpy(SSID_Info.password, pass, sizeof(pass));
    wifi_init_sta();
    expect(set_config_calls == 1, "operator_station_applied_sta_config");
    expect(memcmp(applied_sta.sta.ssid, name, sizeof(name)) == 0, "operator_ssid_reaches_driver");
    expect(memcmp(applied_sta.sta.password, pass, sizeof(pass)) == 0, "operator_passphrase_reaches_driver");
    expect(applied_sta.sta.password[sizeof(pass)] == 0, "operator_passphrase_not_extended");
}

int main(void)
{
    test_empty_station_does_not_install_builtin_passphrase();
    test_unauth_enable_then_boot_does_not_install_builtin_passphrase();
    test_operator_passphrase_is_not_replaced();
    if (failures) {
        fprintf(stderr, "%d assertion(s) failed\n", failures);
        return 1;
    }
    printf("all station credential assertions passed\n");
    return 0;
}
