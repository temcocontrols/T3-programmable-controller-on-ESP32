
/**
 * @file WireGuard_App.h
 * @brief WireGuard gateway module for Temco application.
 *
 * This module provides WireGuard initialization, time synchronization,
 * and networking helpers for the WireGuard Gateway device type.
 *
 * Configuration notes:
 * - All WireGuard configuration (keys, addresses, ports, etc.) can be configured
 *   via Modbus registers (see define.h: wireguard_point.reg.wireguard_* fields)
 * - Configuration is also stored in flash memory (see flash.h: FLASH_WIREGUARD_*)
 * - If Modbus values are not set, the #define defaults below are used as fallback
 * - For Modbus register addresses, see modbus.h (MODBUS_WIREGUARD_* enums)
 */

#ifndef WIREGUARD_APP_H
#define WIREGUARD_APP_H

#include <stdbool.h>
#include <esp_err.h>
#include <esp_wireguard.h>

/**
 * @brief WireGuard persistent keepalive interval in seconds.
 */
#define WG_PERSISTENT_KEEP_ALIVE   25

/**
 * @brief Ping target used for WireGuard connectivity test.
 */
#define WG_PING_ADDRESS            "10.0.0.1"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief read WireGuard configuration data by block for Modbus register access
 *
 * @param addr Modbus register address corresponding to WireGuard configuration item
 * @return 16-bit value read from the specified WireGuard configuration item
 */
uint16_t wireguard_read_by_block(uint16_t addr);

/**
 * @brief write WireGuard configuration data by block from Modbus register
 *
 * @param addr Modbus register address corresponding to WireGuard configuration item
 * @param HeadLen Length of the Modbus header (used to calculate data offset)
 * @param pData Pointer to the Modbus data buffer containing the value to write
 */
void wireguard_write_by_block(uint16_t addr, uint8_t HeadLen, uint8_t *pData);

/**
 * @brief Check whether the WireGuard peer is currently up.
 *
 * @param ctx WireGuard context instance.
 * @return ESP_OK if peer is up, otherwise error code.
 */
esp_err_t wireguard_app_peer_is_up(wireguard_ctx_t *ctx);
bool wireguard_app_is_ready(void);
void wireguard_app_request_reload(void);

/**
 * @brief Tunnel state, as read on Modbus register 2210.
 *
 * Read-only. It is derived from the existing flags and stored now here,
 * so T3000, BACnet and the local screen see one answer.
 */
typedef enum {
    WIREGUARD_STATE_DISABLED = 0,   /* wireguard_enable is 0 */
    WIREGUARD_STATE_INCOMPLETE = 1, /* enabled, keys or addresses missing */
    WIREGUARD_STATE_NO_UNDERLAY = 2,/* enabled, no Wi-Fi and no LTE path */
    WIREGUARD_STATE_CONNECTING = 3, /* tunnel started, peer not yet up */
    WIREGUARD_STATE_UP = 4,         /* handshake done, default route set */
} wireguard_state_t;

/** Underlay in use, as read on Modbus register 2211. */
typedef enum {
    WIREGUARD_UNDERLAY_NONE = 0,
    WIREGUARD_UNDERLAY_WIFI = 1,
    WIREGUARD_UNDERLAY_GSM = 2,
} wireguard_underlay_t;

/** @brief Tunnel state for register 2210. */
uint16_t wireguard_app_state(void);

/** @brief Active underlay for register 2211. */
uint16_t wireguard_app_underlay(void);

/**
 * @brief Set the WireGuard interface as the default route.
 *
 * @param ctx WireGuard context instance.
 * @return ESP_OK on success, otherwise error code.
 */
esp_err_t wireguard_app_set_default(wireguard_ctx_t *ctx);

/**
 * @brief Start a ping session against the configured WireGuard target.
 *
 * @return ESP_OK on success, otherwise error code.
 */
esp_err_t wireguard_app_start_ping(void);

/**
 * @brief WireGuard Gateway main task.
 *
 * This task waits for an AUTO underlay (WiFi or GSM), synchronizes time,
 * sets up the WireGuard interface, waits for the peer to be up, starts a
 * ping session to verify connectivity, and makes WireGuard the default route.
 * Started only while Modbus wireguard_enable is non-zero; exits (self-deletes)
 * when enable is cleared.
 */
void wireguard_gateway_task(void *pvParameters);

/**
 * @brief Lightweight manager: creates/deletes wireguard_gateway_task based on
 *        wireguard_enable (Modbus / flash). Always safe to run on Hub.
 */
void wireguard_manager_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* WIREGUARD_APP_H */