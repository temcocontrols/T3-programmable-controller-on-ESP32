/**
 * @file WireGuard_App.c
 * @brief WireGuard gateway module implementation for Temco application.
 *
 * This module provides WiFi initialization, time synchronization (SNTP),
 * WireGuard setup, and connectivity testing for the WireGuard Gateway device.
 */

#include "WireGuard_App.h"

#include <string.h>
#include <stdbool.h>
#include <inttypes.h>
#include <time.h>
#include <sys/time.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include <esp_event.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <lwip/netdb.h>
#include <lwip/inet.h>
#include <ping/ping_sock.h>
#include <mbedtls/base64.h>
#include "hub_network_manager.h" /* before define.h/user_data.h (#pragma pack(1)) */
#include "define.h"
#include "flash.h"
#include "modbus.h"
#include "rtc.h"
#include "sntp_app.h"
#include "user_data.h"

/* Linked from components/esp_wireguard (x25519.c). */
extern int x25519(uint8_t *out, const uint8_t *scalar, const uint8_t *x1, int clamp);

static void wireguard_clamp_key(uint8_t key[32])
{
    key[0] &= 248;
    key[31] = (key[31] & 127) | 64;
}

static esp_err_t wireguard_key_to_b64(const uint8_t key[32], char *out, size_t out_len)
{
    size_t olen = 0;
    if (!out || out_len < 45) {
        return ESP_ERR_INVALID_ARG;
    }
    if (mbedtls_base64_encode((unsigned char *)out, out_len, &olen, key, 32) != 0) {
        return ESP_FAIL;
    }
    out[olen] = '\0';
    return ESP_OK;
}

static esp_err_t wireguard_b64_to_key(const char *b64, uint8_t key[32])
{
    size_t olen = 0;
    if (!b64 || b64[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (mbedtls_base64_decode(key, 32, &olen, (const unsigned char *)b64, strlen(b64)) != 0) {
        return ESP_FAIL;
    }
    if (olen != 32) {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

esp_err_t wireguard_app_public_from_private(const char *private_b64,
                                            char *public_b64, size_t public_b64_len)
{
    uint8_t priv[32];
    uint8_t pub[32];
    static const uint8_t basepoint[32] = { 9 };

    if (wireguard_b64_to_key(private_b64, priv) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x25519(pub, priv, basepoint, 1) != 0) {
        return ESP_FAIL;
    }
    return wireguard_key_to_b64(pub, public_b64, public_b64_len);
}

esp_err_t wireguard_app_generate_device_keys(char *private_b64, size_t private_b64_len,
                                             char *public_b64, size_t public_b64_len)
{
    uint8_t priv[32];
    uint8_t pub[32];
    static const uint8_t basepoint[32] = { 9 };

    if (!private_b64 || !public_b64) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_fill_random(priv, sizeof(priv));
    wireguard_clamp_key(priv);
    if (x25519(pub, priv, basepoint, 1) != 0) {
        return ESP_FAIL;
    }
    if (wireguard_key_to_b64(priv, private_b64, private_b64_len) != ESP_OK) {
        return ESP_FAIL;
    }
    if (wireguard_key_to_b64(pub, public_b64, public_b64_len) != ESP_OK) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t wireguard_app_generate_psk(char *psk_b64, size_t psk_b64_len)
{
    uint8_t key[32];
    if (!psk_b64) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_fill_random(key, sizeof(key));
    return wireguard_key_to_b64(key, psk_b64, psk_b64_len);
}

extern  EventGroupHandle_t s_wifi_event_group;

static const char *TAG = "wireguard_app";
static wireguard_config_t wg_config = ESP_WIREGUARD_CONFIG_DEFAULT();
static volatile bool s_wireguard_ready = false;
static volatile bool s_wireguard_reload = false;
static esp_ping_handle_t s_ping = NULL;
static TaskHandle_t s_wireguard_gw_task = NULL;

#define WIREGUARD_GW_STACK_SIZE   4096
#define WIREGUARD_GW_TASK_PRIO    (tskIDLE_PRIORITY + 2)

/** Event bit for WiFi connected with IP. */
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

/* AUTO underlay: use first ready path among WiFi and GSM (LTE PPPoS).
 * T3000 WiFi/GSM selector is deferred; keep selection automatic for now.
 */
static bool wireguard_wifi_underlay_ready(void)
{
    return (s_wifi_event_group != NULL) &&
           ((xEventGroupGetBits(s_wifi_event_group) & WIFI_CONNECTED_BIT) != 0);
}

static bool wireguard_gsm_underlay_ready(void)
{
    hub_network_manager_status_t status;

    if (hub_network_manager_get_status(&status) != ESP_OK) {
        return false;
    }

    return status.lte_connected && (status.lte_ip_addr[0] != '\0');
}

static bool wireguard_auto_underlay_ready(const char **underlay_name)
{
    if (wireguard_wifi_underlay_ready()) {
        if (underlay_name != NULL) {
            *underlay_name = "wifi";
        }
        return true;
    }

    if (wireguard_gsm_underlay_ready()) {
        if (underlay_name != NULL) {
            *underlay_name = "gsm";
        }
        return true;
    }

    return false;
}

static bool wireguard_buffer_has_text(uint8_t *buffer, size_t size)
{
    if (buffer == NULL || size == 0)
        return false;

    buffer[size - 1] = '\0';

    return buffer[0] != '\0';
}

static void wireguard_app_on_ping_success(esp_ping_handle_t hdl, void *args)
{
    // uint8_t ttl;
    // uint16_t seqno;
    // uint32_t elapsed_time;
    // uint32_t recv_len;
    // ip_addr_t target_addr;

    // esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO, &seqno, sizeof(seqno));
    // esp_ping_get_profile(hdl, ESP_PING_PROF_TTL, &ttl, sizeof(ttl));
    // esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target_addr, sizeof(target_addr));
    // esp_ping_get_profile(hdl, ESP_PING_PROF_SIZE, &recv_len, sizeof(recv_len));
    // esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &elapsed_time, sizeof(elapsed_time));

    // ESP_LOGI(TAG, "%" PRIu32 " bytes from %s icmp_seq=%" PRIu16 " ttl=%" PRIi8 " time=%" PRIu32 " ms",
            //  recv_len, ipaddr_ntoa(&target_addr), seqno, ttl, elapsed_time);
}

static void wireguard_app_on_ping_timeout(esp_ping_handle_t hdl, void *args)
{
    uint16_t seqno;
    ip_addr_t target_addr;

    esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO, &seqno, sizeof(seqno));
    esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target_addr, sizeof(target_addr));

    ESP_LOGI(TAG, "From %s icmp_seq=%" PRIu16 " timeout", ipaddr_ntoa(&target_addr), seqno);
}

static void wireguard_app_on_ping_end(esp_ping_handle_t hdl, void *args)
{
    uint32_t transmitted;
    uint32_t received;
    uint32_t total_time_ms;

    esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST, &transmitted, sizeof(transmitted));
    esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &received, sizeof(received));
    esp_ping_get_profile(hdl, ESP_PING_PROF_DURATION, &total_time_ms, sizeof(total_time_ms));

    ESP_LOGI(TAG, "%" PRIu32 " packets transmitted, %" PRIu32 " received, time %" PRIu32 "ms",
             transmitted, received, total_time_ms);
}


/**
 * @brief Read WireGuard data by block for Modbus register access
 * Supports reading both single bytes (IPs) and word values (port)
 */
uint16_t wireguard_read_by_block(uint16_t addr)
{
	uint8_t item = 0;

	if (addr == MODBUS_WIREGUARD_ENABLE)
    {
		return wireguard_point.reg.wireguard_enable;
	}
	else if ((addr >= MODBUS_WIREGUARD_PRIVATE_KEY_START) &&
		(addr <= MODBUS_WIREGUARD_PRIVATE_KEY_END))
    {
		item = addr - MODBUS_WIREGUARD_PRIVATE_KEY_START;
		if (item * 2 + 1 < sizeof(wireguard_point.reg.wireguard_private_key))
        {
			return (wireguard_point.reg.wireguard_private_key[item * 2] << 8) |
				wireguard_point.reg.wireguard_private_key[item * 2 + 1];
		}
	}
	else if ((addr >= MODBUS_WIREGUARD_PEER_PUBLIC_KEY_START) &&
		(addr <= MODBUS_WIREGUARD_PEER_PUBLIC_KEY_END))
    {
		item = addr - MODBUS_WIREGUARD_PEER_PUBLIC_KEY_START;
		if (item * 2 + 1 < sizeof(wireguard_point.reg.wireguard_peer_public_key))
        {
			return (wireguard_point.reg.wireguard_peer_public_key[item * 2] << 8) |
				wireguard_point.reg.wireguard_peer_public_key[item * 2 + 1];
		}
	}
	else if ((addr >= MODBUS_WIREGUARD_PRESHARED_KEY_START) &&
		(addr <= MODBUS_WIREGUARD_PRESHARED_KEY_END))
    {
		item = addr - MODBUS_WIREGUARD_PRESHARED_KEY_START;
		if (item * 2 + 1 < sizeof(wireguard_point.reg.wireguard_preshared_key))
        {
			return (wireguard_point.reg.wireguard_preshared_key[item * 2] << 8) |
				wireguard_point.reg.wireguard_preshared_key[item * 2 + 1];
		}
	}
	else if ((addr >= MODBUS_WIREGUARD_LOCAL_IP1) &&
		(addr <= MODBUS_WIREGUARD_LOCAL_IP4))
    {
		item = addr - MODBUS_WIREGUARD_LOCAL_IP1;
		return wireguard_point.reg.wireguard_local_ip[item];
	}
	else if (addr == MODBUS_WIREGUARD_PORT)
    {
		return wireguard_point.reg.wireguard_port;
	}
	else if ((addr >= MODBUS_WIREGUARD_PEER_IP1) &&
		(addr <= MODBUS_WIREGUARD_PEER_IP4))
    {
		item = addr - MODBUS_WIREGUARD_PEER_IP1;
		return wireguard_point.reg.wireguard_peer_ip[item];
	}

	return 0;
}

static bool wireguard_write_register(uint16_t addr, uint16_t value_word)
{
	uint8_t item = 0;
	uint8_t value = value_word & 0xff;

	if (addr == MODBUS_WIREGUARD_ENABLE)
    {
		wireguard_point.reg.wireguard_enable = value ? 1 : 0;
		return true;
	}
	else if ((addr >= MODBUS_WIREGUARD_PRIVATE_KEY_START) &&
		(addr <= MODBUS_WIREGUARD_PRIVATE_KEY_END))
        {
		item = addr - MODBUS_WIREGUARD_PRIVATE_KEY_START;
		if (item * 2 + 1 < sizeof(wireguard_point.reg.wireguard_private_key))
        {
			wireguard_point.reg.wireguard_private_key[item * 2] = value_word >> 8;
			wireguard_point.reg.wireguard_private_key[item * 2 + 1] = value;
			return true;
		}
	}
	else if ((addr >= MODBUS_WIREGUARD_PEER_PUBLIC_KEY_START) &&
		(addr <= MODBUS_WIREGUARD_PEER_PUBLIC_KEY_END))
    {
		item = addr - MODBUS_WIREGUARD_PEER_PUBLIC_KEY_START;
		if (item * 2 + 1 < sizeof(wireguard_point.reg.wireguard_peer_public_key))
        {
			wireguard_point.reg.wireguard_peer_public_key[item * 2] = value_word >> 8;
			wireguard_point.reg.wireguard_peer_public_key[item * 2 + 1] = value;
			return true;
		}
	}
	else if ((addr >= MODBUS_WIREGUARD_PRESHARED_KEY_START) &&
		(addr <= MODBUS_WIREGUARD_PRESHARED_KEY_END))
    {
		item = addr - MODBUS_WIREGUARD_PRESHARED_KEY_START;
		if (item * 2 + 1 < sizeof(wireguard_point.reg.wireguard_preshared_key))
        {
			wireguard_point.reg.wireguard_preshared_key[item * 2] = value_word >> 8;
			wireguard_point.reg.wireguard_preshared_key[item * 2 + 1] = value;
			return true;
		}
	}
	else if ((addr >= MODBUS_WIREGUARD_LOCAL_IP1) &&
		(addr <= MODBUS_WIREGUARD_LOCAL_IP4))
    {
		item = addr - MODBUS_WIREGUARD_LOCAL_IP1;
		wireguard_point.reg.wireguard_local_ip[item] = value;
		return true;
	}
	else if (addr == MODBUS_WIREGUARD_PORT)
    {
		wireguard_point.reg.wireguard_port = value_word;
		return true;
	}
	else if ((addr >= MODBUS_WIREGUARD_PEER_IP1) &&
		(addr <= MODBUS_WIREGUARD_PEER_IP4))
    {
		item = addr - MODBUS_WIREGUARD_PEER_IP1;
		wireguard_point.reg.wireguard_peer_ip[item] = value;
		return true;
	}

	return false;
}

/**
 * @brief Write WireGuard data by block from Modbus register
 * Supports both single register writes and multiple register writes.
 * Automatically saves to flash after valid data is written.
 */
void wireguard_write_by_block(uint16_t addr, uint8_t HeadLen, uint8_t *pData)
{
	bool changed = false;

	if (pData == NULL)
		return;

	if (pData[HeadLen + 1] == MULTIPLE_WRITE_VARIABLES)
    {
		uint16_t quantity = ((uint16_t)pData[HeadLen + 4] << 8) | pData[HeadLen + 5];
		uint8_t byte_count = pData[HeadLen + 6];

		for (uint16_t index = 0; index < quantity; index++)
        {
			uint16_t data_offset = HeadLen + 7 + (index * 2);

			if ((index * 2 + 1) >= byte_count)
				break;

			uint16_t value_word = ((uint16_t)pData[data_offset] << 8) |
				pData[data_offset + 1];

			changed |= wireguard_write_register(addr + index, value_word);
		}
	}
	else
    {
		uint16_t value_word = ((uint16_t)pData[HeadLen + 4] << 8) |
			pData[HeadLen + 5];

		changed = wireguard_write_register(addr, value_word);
	}

	if (changed)
		save_wireguard_config_to_flash();
}

static bool wireguard_config_valid(void)
{
    if (wireguard_point.reg.wireguard_enable == 0)
        return false;

    if (!wireguard_buffer_has_text(wireguard_point.reg.wireguard_private_key,
        sizeof(wireguard_point.reg.wireguard_private_key)))
        return false;

    if (!wireguard_buffer_has_text(wireguard_point.reg.wireguard_peer_public_key,
        sizeof(wireguard_point.reg.wireguard_peer_public_key)))
        return false;

    if (wireguard_point.reg.wireguard_peer_ip[0] == 0 &&
        wireguard_point.reg.wireguard_peer_ip[1] == 0 &&
        wireguard_point.reg.wireguard_peer_ip[2] == 0 &&
        wireguard_point.reg.wireguard_peer_ip[3] == 0)
        return false;

    if (wireguard_point.reg.wireguard_local_ip[0] == 0 &&
        wireguard_point.reg.wireguard_local_ip[1] == 0 &&
        wireguard_point.reg.wireguard_local_ip[2] == 0 &&
        wireguard_point.reg.wireguard_local_ip[3] == 0)
        return false;

    return true;
}

void wireguard_app_request_reload(void)
{
    s_wireguard_ready = false;
    s_wireguard_reload = true;
}

static bool wireguard_app_load_config(void)
{
    static char local_ip[16];
    static char peer_ip[16];

    if (!wireguard_config_valid())
        return false;

    memset(&wg_config, 0, sizeof(wg_config));

    /* Keys */
    wg_config.private_key =
        (const char *)wireguard_point.reg.wireguard_private_key;

    wg_config.public_key =
        (const char *)wireguard_point.reg.wireguard_peer_public_key;

    wireguard_buffer_has_text(wireguard_point.reg.wireguard_preshared_key,
        sizeof(wireguard_point.reg.wireguard_preshared_key));

    if (strlen((char *)wireguard_point.reg.wireguard_preshared_key))
    {
        wg_config.preshared_key =
            (const char *)wireguard_point.reg.wireguard_preshared_key;
    }
    else
    {
        wg_config.preshared_key = NULL;
    }

    /* Local VPN IP */
    snprintf(local_ip,
             sizeof(local_ip),
             "%u.%u.%u.%u",
             wireguard_point.reg.wireguard_local_ip[0],
             wireguard_point.reg.wireguard_local_ip[1],
             wireguard_point.reg.wireguard_local_ip[2],
             wireguard_point.reg.wireguard_local_ip[3]);

    wg_config.allowed_ip = local_ip;

    /* Peer Endpoint */
    snprintf(peer_ip,
             sizeof(peer_ip),
             "%u.%u.%u.%u",
             wireguard_point.reg.wireguard_peer_ip[0],
             wireguard_point.reg.wireguard_peer_ip[1],
             wireguard_point.reg.wireguard_peer_ip[2],
             wireguard_point.reg.wireguard_peer_ip[3]);

    wg_config.endpoint = peer_ip;

    /* Ports */
    wg_config.listen_port = wireguard_point.reg.wireguard_port;
    wg_config.port        = wireguard_point.reg.wireguard_port;

    /* Defaults */
    wg_config.allowed_ip_mask = "255.255.255.0";
    wg_config.persistent_keepalive = 25;

    ESP_LOGI(TAG, "WireGuard configuration loaded");
    ESP_LOGI(TAG, "VPN IP      : %s", wg_config.allowed_ip);
    ESP_LOGI(TAG, "Peer IP     : %s", wg_config.endpoint);
    ESP_LOGI(TAG, "Listen Port : %d", wg_config.listen_port);
    return true;
}

static void wireguard_app_stop_ping(void)
{
    if (s_ping == NULL)
        return;

    esp_ping_stop(s_ping);
    esp_ping_delete_session(s_ping);
    s_ping = NULL;
}

static void wireguard_app_teardown(wireguard_ctx_t *ctx)
{
    s_wireguard_ready = false;
    wireguard_app_stop_ping();

    if (ctx == NULL || ctx->netif == NULL)
        return;

    ESP_LOGI(TAG, "Deinitializing WireGuard");
    esp_err_t err = esp_wireguard_disconnect(ctx);
    if (err != ESP_OK)
        ESP_LOGW(TAG, "esp_wireguard_disconnect: %s", esp_err_to_name(err));
}

esp_err_t wireguard_app_setup(wireguard_ctx_t *ctx)
{
    esp_err_t err;

    ESP_LOGI(TAG, "Initializing WireGuard.");

    if (!wireguard_app_load_config())
    {
        ESP_LOGW(TAG, "WireGuard configuration not valid");
        return ESP_ERR_INVALID_STATE;
    }

    err = esp_wireguard_init(&wg_config, ctx);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_wireguard_init: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "Connecting to WireGuard peer.");
    err = esp_wireguard_connect(ctx);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_wireguard_connect: %s", esp_err_to_name(err));
        return err;
    }

    return ESP_OK;
}

esp_err_t wireguard_app_peer_is_up(wireguard_ctx_t *ctx)
{
    return esp_wireguardif_peer_is_up(ctx);
}

bool wireguard_app_is_ready(void)
{
    return s_wireguard_ready;
}

esp_err_t wireguard_app_set_default(wireguard_ctx_t *ctx)
{
    return esp_wireguard_set_default(ctx);
}

esp_err_t wireguard_app_start_ping(void)
{
    ip_addr_t target_addr;
    struct addrinfo *res = NULL;
    struct addrinfo hint;
    esp_ping_handle_t ping;
    esp_ping_config_t ping_config = ESP_PING_DEFAULT_CONFIG();
    esp_ping_callbacks_t cbs = {
        .on_ping_success = wireguard_app_on_ping_success,
        .on_ping_timeout = wireguard_app_on_ping_timeout,
        .on_ping_end = wireguard_app_on_ping_end,
        .cb_args = NULL,
    };
    esp_err_t err;

    memset(&hint, 0, sizeof(hint));
    memset(&target_addr, 0, sizeof(target_addr));

    if (lwip_getaddrinfo(WG_PING_ADDRESS, NULL, &hint, &res) != 0)
    {
        ESP_LOGE(TAG, "lwip_getaddrinfo failed for %s", WG_PING_ADDRESS);
        return ESP_FAIL;
    }

    struct in_addr addr4 = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    inet_addr_to_ip4addr(ip_2_ip4(&target_addr), &addr4);
    lwip_freeaddrinfo(res);

    ESP_LOGI(TAG, "Ping target: %s", WG_PING_ADDRESS);

    ping_config.target_addr = target_addr;
    ping_config.count = ESP_PING_COUNT_INFINITE;

    wireguard_app_stop_ping();

    err = esp_ping_new_session(&ping_config, &cbs, &ping);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ping_new_session failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_ping_start(ping);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ping_start failed: %s", esp_err_to_name(err));
        esp_ping_delete_session(ping);
        return err;
    }

    s_ping = ping;
    return ESP_OK;
}

/**
 * @brief WireGuard Gateway task - initializes WireGuard and handles connectivity.
 * Exits and self-deletes when wireguard_enable is cleared.
 */
void wireguard_gateway_task(void *pvParameters)
{
    wireguard_ctx_t wg_ctx = {0};
    bool started = false;

    ESP_LOGI(TAG, "WireGuard gateway task started");
    load_wireguard_config_from_flash();

    while (1)
    {
        const char *underlay_name = NULL;
        bool want_on;
        bool reload;
        static uint8_t s_wait_cfg_log;

        vTaskDelay(1000 / portTICK_PERIOD_MS);

        /* Enable cleared at runtime: tear down tunnel and delete this task. */
        if (wireguard_point.reg.wireguard_enable == 0) {
            if (started) {
                ESP_LOGI(TAG, "WireGuard disabled — stopping tunnel");
                wireguard_app_teardown(&wg_ctx);
                started = false;
            }
            ESP_LOGI(TAG, "WireGuard gateway task exiting (enable=0)");
            s_wireguard_gw_task = NULL;
            vTaskDelete(NULL);
            return;
        }

        if (!wireguard_auto_underlay_ready(&underlay_name)) {
            if (started) {
                ESP_LOGW(TAG, "Underlay lost, stopping WireGuard");
                wireguard_app_teardown(&wg_ctx);
                started = false;
            }
            continue;
        }

        /* WireGuard handshake needs a sane clock. If unset, start default SNTP. */
        {
            time_t now = 0;
            struct tm t;
            int sys_year;
            bool time_ok;
            static bool s_sntp_kicked;
            static uint8_t s_sntp_wait_sec;

            time(&now);
            gmtime_r(&now, &t);
            sys_year = t.tm_year + 1900;
            time_ok = (sys_year >= 2024) || (rtc_date.year >= 2024);

            if (time_ok || (SNTPC_GetState() == SNTP_STATE_GET_DONE)) {
                s_sntp_kicked = false;
                s_sntp_wait_sec = 0;
            } else {
                if (!s_sntp_kicked) {
                    ESP_LOGI(TAG,
                             "No valid time (sys=%d rtc=%d) — starting default SNTP",
                             sys_year,
                             (int)rtc_date.year);
                    /* sntp_start_default(): Hub→IPv4/LTE-safe; other devices→hostname NTP. */
                    sntp_start_default();
                    s_sntp_kicked = true;
                    s_sntp_wait_sec = 0;
                }

                if (SNTPC_GetState() == SNTP_STATE_TIMEOUT) {
                    ESP_LOGW(TAG, "Default SNTP timed out — retrying");
                    s_sntp_kicked = false;
                    s_sntp_wait_sec = 0;
                    continue;
                }

                if (!started) {
                    s_sntp_wait_sec++;
                    if ((s_sntp_wait_sec == 1) || ((s_sntp_wait_sec % 10) == 0)) {
                        ESP_LOGI(TAG,
                                 "Waiting for SNTP time (sys=%d rtc=%d state=%u)... (%u/90 s)",
                                 sys_year,
                                 (int)rtc_date.year,
                                 (unsigned)SNTPC_GetState(),
                                 (unsigned)s_sntp_wait_sec);
                    }
                }
                if (s_sntp_wait_sec < 90) {
                    continue;
                }
                ESP_LOGW(TAG, "SNTP wait cap (90 s) — retrying default SNTP before WireGuard");
                s_sntp_kicked = false;
                s_sntp_wait_sec = 0;
                continue;
            }
        }

        want_on = wireguard_config_valid();
        reload = s_wireguard_reload;

        if (started && (!want_on || reload)) {
            ESP_LOGI(TAG, "%s WireGuard", want_on ? "Reloading" : "Disabling");
            wireguard_app_teardown(&wg_ctx);
            started = false;
            s_wireguard_reload = false;
        }

        if (!want_on) {
            if (s_wait_cfg_log == 0) {
                bool has_priv = wireguard_buffer_has_text(
                    wireguard_point.reg.wireguard_private_key,
                    sizeof(wireguard_point.reg.wireguard_private_key));
                bool has_pub = wireguard_buffer_has_text(
                    wireguard_point.reg.wireguard_peer_public_key,
                    sizeof(wireguard_point.reg.wireguard_peer_public_key));
                bool has_local =
                    (wireguard_point.reg.wireguard_local_ip[0] |
                     wireguard_point.reg.wireguard_local_ip[1] |
                     wireguard_point.reg.wireguard_local_ip[2] |
                     wireguard_point.reg.wireguard_local_ip[3]) != 0;
                bool has_peer =
                    (wireguard_point.reg.wireguard_peer_ip[0] |
                     wireguard_point.reg.wireguard_peer_ip[1] |
                     wireguard_point.reg.wireguard_peer_ip[2] |
                     wireguard_point.reg.wireguard_peer_ip[3]) != 0;
                ESP_LOGW(TAG,
                         "WireGuard config incomplete (enable=%u): priv=%d pub=%d local_ip=%d peer_ip=%d port=%u",
                         (unsigned)wireguard_point.reg.wireguard_enable,
                         has_priv ? 1 : 0,
                         has_pub ? 1 : 0,
                         has_local ? 1 : 0,
                         has_peer ? 1 : 0,
                         (unsigned)wireguard_point.reg.wireguard_port);
                s_wait_cfg_log = 10;
            } else {
                s_wait_cfg_log--;
            }
            continue;
        }
        s_wait_cfg_log = 0;

        if (!started && want_on) {
            ESP_LOGI(TAG, "Initializing WireGuard on %s",
                     underlay_name != NULL ? underlay_name : "underlay");
            if (wireguard_app_setup(&wg_ctx) != ESP_OK) {
                ESP_LOGE(TAG, "WireGuard setup failed");
                vTaskDelay(4000 / portTICK_PERIOD_MS);
                continue;
            }
            started = true;
            s_wireguard_reload = false;
        }

        if (started && !s_wireguard_ready) {
            if (wireguard_app_peer_is_up(&wg_ctx) == ESP_OK) {
                ESP_LOGI(TAG, "WireGuard peer is up");
                if (wireguard_app_set_default(&wg_ctx) != ESP_OK) {
                    ESP_LOGW(TAG, "Failed to set WireGuard as default route");
                } else {
                    ESP_LOGI(TAG, "WireGuard set as default route");
                }
                if (wireguard_app_start_ping() != ESP_OK)
                    ESP_LOGW(TAG, "Ping initialization failed");
                s_wireguard_ready = true;
            } else {
                ESP_LOGI(TAG, "Waiting for WireGuard peer...");
            }
        } else if (started && s_wireguard_ready) {
            /* Re-assert after hub_net_mgr may restore underlay default. */
            (void)wireguard_app_set_default(&wg_ctx);
        }
    }
}

/**
 * @brief Create/delete wireguard_gateway_task from Modbus wireguard_enable.
 */
void wireguard_manager_task(void *pvParameters)
{
    static uint8_t s_disabled_log;

    (void)pvParameters;

    ESP_LOGI(TAG, "WireGuard manager started");
    load_wireguard_config_from_flash();

    while (1) {
        bool enabled = (wireguard_point.reg.wireguard_enable != 0);

        if (enabled) {
            s_disabled_log = 0;
            if (s_wireguard_gw_task == NULL) {
                BaseType_t ok = xTaskCreate(wireguard_gateway_task,
                                            "wireguard_gw",
                                            WIREGUARD_GW_STACK_SIZE,
                                            NULL,
                                            WIREGUARD_GW_TASK_PRIO,
                                            &s_wireguard_gw_task);
                if (ok == pdPASS) {
                    ESP_LOGI(TAG, "WireGuard enabled — gateway task created");
                } else {
                    s_wireguard_gw_task = NULL;
                    ESP_LOGE(TAG, "Failed to create WireGuard gateway task");
                }
            }
        } else if (s_wireguard_gw_task != NULL) {
            /* Gateway task self-exits when it sees enable=0; wait for it. */
            if (s_disabled_log == 0) {
                ESP_LOGI(TAG, "WireGuard disabled — waiting for gateway task exit");
                s_disabled_log = 1;
            }
        } else if (s_disabled_log == 0) {
            ESP_LOGI(TAG, "WireGuard enable=0 — gateway task not running");
            s_disabled_log = 1;
        }

        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

