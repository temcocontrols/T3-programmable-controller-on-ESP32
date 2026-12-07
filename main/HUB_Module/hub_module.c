#include "hub_module.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

#include "a7608.h"
#include "hub_lte_pppos.h"
#include "hub_network_manager.h"
#include "hub_api_bind.h"
#include "hub_snmp_trap.h"
#include "hub_api_tls.h"
#include "hub_history_window.h"

static const char *TAG = "hub_module";

static bool s_hub_module_initialized;

esp_err_t hub_module_init(void)
{
    esp_err_t first_error = ESP_OK;

    esp_err_t ret = hub_network_manager_init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "hub_network_manager_init failed: %s", esp_err_to_name(ret));
        first_error = ret;
    }

    ret = hub_lte_pppos_init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "hub_lte_pppos_init failed: %s", esp_err_to_name(ret));
        if (first_error == ESP_OK) {
            first_error = ret;
        }
    }

    s_hub_module_initialized = (first_error == ESP_OK);

    // Read-only API for Grafana. Started independently of the LTE result: on a
    // wired bench the W5500 is what matters, and the API should come up anyway.
    esp_err_t api = hub_api_bind();
    if (api != ESP_OK) {
        ESP_LOGW(TAG, "hub_api_bind failed: %s", esp_err_to_name(api));
    }

    // What the customer's T3000 history settings ask for, against what the flash
    // ring can hold. One line at boot; the storage layer reads the same numbers.
    hub_history_window_note();

    // The CM5 heard traps from field devices and the hub never did, so an alarm
    // raised between two polls was lost at the swap. Socket opens here; a decode
    // failure only costs that datagram, never the boot.
    esp_err_t trap = hub_snmp_trap_start();
    if (trap != ESP_OK) {
        ESP_LOGW(TAG, "hub_snmp_trap_start failed: %s", esp_err_to_name(trap));
    }

    // Same handlers again on 443, for a customer whose scanner refuses plain
    // HTTP. A failure here leaves the HTTP listener untouched and must not stop
    // the boot: Modbus and the screens do not depend on this port.
    esp_err_t tls = hub_api_tls_start();
    if (tls != ESP_OK) {
        ESP_LOGW(TAG, "hub_api_tls_start failed: %s", esp_err_to_name(tls));
    }

    return first_error;
}

esp_err_t hub_module_process(void)
{
    hub_network_manager_select_active_interface();
    return hub_lte_pppos_process();
}

esp_err_t hub_module_start_lte(void)
{
    esp_err_t ret = hub_network_manager_set_policy(HUB_NET_POLICY_FORCE_LTE);
    if (ret != ESP_OK) {
        return ret;
    }

    ESP_LOGI(TAG, "LTE PPPoS start requested");
    return hub_lte_pppos_request_start();
}

esp_err_t hub_module_stop_lte(void)
{
    return hub_lte_pppos_request_stop();
}

const char *hub_module_active_interface_name(void)
{
    return hub_network_manager_interface_name((hub_network_interface_t)hub_network_manager_get_active_interface());
}

esp_err_t hub_module_get_status(hub_module_status_t *status)
{
    if (status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(status, 0, sizeof(*status));
    status->initialized = s_hub_module_initialized;

    hub_lte_pppos_status_t lte_pppos_status;
    esp_err_t first_error = hub_lte_pppos_get_status(&lte_pppos_status);
    if (first_error == ESP_OK) {
        status->pppos_running = hub_lte_pppos_is_running();
        status->pppos_state = (int)lte_pppos_status.state;
        status->uart_owner = (int)lte_pppos_status.uart_owner;
    }
    status->pppos_enabled = hub_lte_pppos_is_enabled();

    hub_network_manager_status_t network_status;
    esp_err_t ret = hub_network_manager_get_status(&network_status);
    if ((first_error == ESP_OK) && (ret != ESP_OK)) {
        first_error = ret;
    }
    if (ret == ESP_OK) {
        status->eth_link_up = network_status.eth_link_up;
        status->eth_has_ip = network_status.eth_has_ip;
        status->lte_connected = network_status.lte_connected;
        status->network_policy = (int)network_status.policy;
        status->ethernet_allowed = hub_network_manager_is_ethernet_allowed();
        status->lte_allowed = hub_network_manager_is_lte_allowed();
        status->active_interface = (int)network_status.active_interface;
        snprintf(status->lte_ip, sizeof(status->lte_ip), "%s", network_status.lte_ip_addr);
    }

    return first_error;
}

esp_err_t hub_module_dump_status(void)
{
    hub_module_status_t status;
    esp_err_t ret = hub_module_get_status(&status);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "hub_module_get_status failed: %s", esp_err_to_name(ret));
        return ret;
    }

    hub_lte_pppos_runtime_t pppos_runtime;
    ret = hub_lte_pppos_get_runtime(&pppos_runtime);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "hub_lte_pppos_get_runtime failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG,
             "status: initialized=%d network_policy=%s ethernet_allowed=%d lte_allowed=%d eth_link_up=%d eth_has_ip=%d lte_connected=%d lte_ip=%s active_interface=%s pppos_enabled=%d pppos_running=%d a7608_service_state=%s a7608_paused=%d uart_owner=%d pppos_state=%s pppos_start_requested=%d pppos_stop_requested=%d pppos_runtime_ppp_netif_created=%d pppos_runtime_modem_created=%d pppos_runtime_data_mode_entered=%d pppos_runtime_ppp_started=%d pppos_last_error=%s pppos_last_reason=%s a7608_pause_requested=%d",
             status.initialized,
             hub_network_manager_policy_name((hub_network_policy_t)status.network_policy),
             status.ethernet_allowed,
             status.lte_allowed,
             status.eth_link_up,
             status.eth_has_ip,
             status.lte_connected,
             status.lte_ip[0] != '\0' ? status.lte_ip : "-",
             hub_network_manager_interface_name((hub_network_interface_t)status.active_interface),
             status.pppos_enabled,
             status.pppos_running,
             a7608_service_state_name(a7608_get_service_state()),
             a7608_is_paused(),
             status.uart_owner,
             hub_lte_pppos_state_name((hub_ppp_state_t)status.pppos_state),
             hub_lte_pppos_start_requested(),
             hub_lte_pppos_stop_requested(),
             pppos_runtime.ppp_netif_created,
             pppos_runtime.modem_created,
             pppos_runtime.data_mode_entered,
             pppos_runtime.ppp_started,
             esp_err_to_name(hub_lte_pppos_get_last_error()),
             hub_lte_pppos_get_last_reason(),
             a7608_is_pause_requested());

    hub_lte_pppos_preflight_t preflight;
    memset(&preflight, 0, sizeof(preflight));
    ret = hub_lte_pppos_preflight_check(&preflight);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "hub_lte_pppos_preflight_check failed: %s", esp_err_to_name(ret));
        return ret;
    }

    const char *preflight_reason = preflight.reason[0] != '\0' ? preflight.reason : hub_lte_pppos_preflight_reason();
    if ((preflight_reason == NULL) || (preflight_reason[0] == '\0')) {
        preflight_reason = "Preflight not ready";
    }

    ESP_LOGI(TAG,
             "pppos_preflight: ready=%d reason=%s config_valid=%d pppos_enabled=%d uart_available=%d uart_owner=%d modem_status_known=%d sim_ready=%d registered=%d has_signal=%d rssi=%d has_apn=%d apn=%s",
             preflight.ready_to_start,
             preflight_reason,
             preflight.config_valid,
             preflight.pppos_enabled,
             preflight.uart_available,
             preflight.uart_owner,
             preflight.modem_status_known,
             preflight.sim_ready,
             preflight.registered_to_network,
             preflight.has_signal,
             preflight.rssi,
             preflight.has_apn,
             preflight.apn[0] != '\0' ? preflight.apn : "-");

    return ESP_OK;
}
