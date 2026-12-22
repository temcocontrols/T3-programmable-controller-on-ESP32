#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "cJSON.h"

#include "wifi.h"
#include "define.h"
#include "user_data.h"
#include "flash.h"
#include "WireGuard_App.h"
#include "web_api.h"

static const char *TAG = "WEB_API";

static void format_ipv4(char *out, size_t out_len, const uint8_t ip[4])
{
    snprintf(out, out_len, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static bool parse_ipv4(const char *text, uint8_t out[4])
{
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (!text || sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
        return false;
    }
    if (a > 255 || b > 255 || c > 255 || d > 255) {
        return false;
    }
    out[0] = (uint8_t)a;
    out[1] = (uint8_t)b;
    out[2] = (uint8_t)c;
    out[3] = (uint8_t)d;
    return true;
}

static void copy_key_field(uint8_t *dst, size_t dst_size, const cJSON *item)
{
    if (!cJSON_IsString(item) || !item->valuestring) {
        return;
    }
    /* Ignore empty strings so a partial save does not wipe existing keys. */
    if (item->valuestring[0] == '\0') {
        return;
    }
    memset(dst, 0, dst_size);
    strncpy((char *)dst, item->valuestring, dst_size - 1);
}

/* Helper: send cJSON object and free it */
static esp_err_t send_json_response(httpd_req_t *req, cJSON *root)
{
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json_str) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    free(json_str);
    return res;
}

static esp_err_t send_json_error(httpd_req_t *req, const char *message)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    cJSON_AddBoolToObject(root, "ok", false);
    cJSON_AddStringToObject(root, "error", message ? message : "error");
    return send_json_response(req, root);
}

static int recv_request_body(httpd_req_t *req, char *buf, int buf_size)
{
    int total = 0;
    int content_len = req->content_len;

    if (content_len > 0) {
        if (content_len >= buf_size) {
            return -1;
        }
        while (total < content_len) {
            int ret = httpd_req_recv(req, buf + total, content_len - total);
            if (ret <= 0) {
                return -1;
            }
            total += ret;
        }
        buf[total] = '\0';
        return total;
    }

    /* Some clients omit Content-Length; read until socket has no more data. */
    while (total < buf_size - 1) {
        int ret = httpd_req_recv(req, buf + total, buf_size - 1 - total);
        if (ret < 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
                break;
            }
            return -1;
        }
        if (ret == 0) {
            break;
        }
        total += ret;
        if (ret < 256) {
            break;
        }
    }
    buf[total] = '\0';
    return total;
}

/* GET /api/dashboard */
static esp_err_t api_dashboard_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    int64_t uptime_sec = esp_timer_get_time() / 1000000LL;
    char eth_ip[24];
    char wifi_ip[24];
    snprintf(eth_ip, sizeof(eth_ip), "%u.%u.%u.%u",
             Modbus.ip_addr[0], Modbus.ip_addr[1], Modbus.ip_addr[2], Modbus.ip_addr[3]);
    snprintf(wifi_ip, sizeof(wifi_ip), "%u.%u.%u.%u",
             SSID_Info.ip_addr[0], SSID_Info.ip_addr[1], SSID_Info.ip_addr[2], SSID_Info.ip_addr[3]);

    cJSON_AddStringToObject(root, "device", "Temco Tstat11 Controller");
    cJSON_AddNumberToObject(root, "uptime_sec", (double)uptime_sec);
    cJSON_AddNumberToObject(root, "free_heap", (double)esp_get_free_heap_size());
    cJSON_AddStringToObject(root, "eth_ip", eth_ip);
    cJSON_AddStringToObject(root, "wifi_ip", wifi_ip);
    cJSON_AddStringToObject(root, "wifi_ssid", (const char *)SSID_Info.name);
    cJSON_AddBoolToObject(root, "wifi_connected", SSID_Info.IP_Wifi_Status == WIFI_NORMAL);
    cJSON_AddBoolToObject(root, "eth_connected", Modbus.ethernet_status == 4);

    /* TODO: Replace with real active alarm count and key sensor summary */
    cJSON_AddNumberToObject(root, "active_alarms", 0);
    cJSON_AddNumberToObject(root, "inputs_count", 0);
    cJSON_AddNumberToObject(root, "outputs_count", 0);

    return send_json_response(req, root);
}

/* GET /api/live */
static esp_err_t api_live_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    cJSON_AddNumberToObject(root, "timestamp", (double)(esp_timer_get_time() / 1000000LL));

    /* TODO: Populate from real inputs[], outputs[], vars[] in user_data / IO control */
    cJSON *inputs = cJSON_AddArrayToObject(root, "inputs");
    cJSON *outputs = cJSON_AddArrayToObject(root, "outputs");
    cJSON *vars = cJSON_AddArrayToObject(root, "vars");

    cJSON *sample_in = cJSON_CreateObject();
    cJSON_AddStringToObject(sample_in, "id", "IN1");
    cJSON_AddStringToObject(sample_in, "label", "Zone Temp");
    cJSON_AddNumberToObject(sample_in, "value", 23.5);
    cJSON_AddStringToObject(sample_in, "unit", "C");
    cJSON_AddStringToObject(sample_in, "status", "OK");
    cJSON_AddItemToArray(inputs, sample_in);

    cJSON *sample_out = cJSON_CreateObject();
    cJSON_AddStringToObject(sample_out, "id", "OUT1");
    cJSON_AddStringToObject(sample_out, "label", "Fan Relay");
    cJSON_AddNumberToObject(sample_out, "value", 1);
    cJSON_AddStringToObject(sample_out, "unit", "ON/OFF");
    cJSON_AddStringToObject(sample_out, "status", "AUTO");
    cJSON_AddItemToArray(outputs, sample_out);

    cJSON *sample_var = cJSON_CreateObject();
    cJSON_AddStringToObject(sample_var, "id", "VAR1");
    cJSON_AddStringToObject(sample_var, "label", "Setpoint");
    cJSON_AddNumberToObject(sample_var, "value", 22.0);
    cJSON_AddStringToObject(sample_var, "unit", "C");
    cJSON_AddStringToObject(sample_var, "status", "AUTO");
    cJSON_AddItemToArray(vars, sample_var);

    return send_json_response(req, root);
}

/* GET /api/alarms */
static esp_err_t api_alarms_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    /* TODO: Populate from real alarm table (alarms[]) */
    cJSON *alarms = cJSON_AddArrayToObject(root, "alarms");
    (void)alarms;

    return send_json_response(req, root);
}

/* POST /api/alarms/ack */
static esp_err_t api_alarms_ack_post_handler(httpd_req_t *req)
{
    char buf[128] = {0};
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len < 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Alarm ack request: %s", buf);

    /* TODO: Acknowledge alarm by ID in alarm table */
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    return send_json_response(req, root);
}

/* GET /api/history */
static esp_err_t api_history_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    /* TODO: Populate from real trendlog records */
    cJSON_AddStringToObject(root, "point", "IN1");
    cJSON_AddStringToObject(root, "unit", "C");
    cJSON *samples = cJSON_AddArrayToObject(root, "samples");

    const double demo_vals[] = {22.1, 22.4, 22.8, 23.1, 23.5, 23.3, 23.0, 22.9};
    int64_t now = esp_timer_get_time() / 1000000LL;
    for (int i = 0; i < 8; i++) {
        cJSON *pt = cJSON_CreateObject();
        cJSON_AddNumberToObject(pt, "t", (double)(now - (7 - i) * 300));
        cJSON_AddNumberToObject(pt, "v", demo_vals[i]);
        cJSON_AddItemToArray(samples, pt);
    }

    return send_json_response(req, root);
}

/* GET /api/config */
static esp_err_t api_config_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    char eth_ip[24];
    char eth_mask[24];
    char eth_gw[24];
    char wg_local[24];
    char wg_peer[24];
    format_ipv4(eth_ip, sizeof(eth_ip), Modbus.ip_addr);
    format_ipv4(eth_mask, sizeof(eth_mask), Modbus.subnet);
    format_ipv4(eth_gw, sizeof(eth_gw), Modbus.getway);
    format_ipv4(wg_local, sizeof(wg_local), wireguard_point.reg.wireguard_local_ip);
    format_ipv4(wg_peer, sizeof(wg_peer), wireguard_point.reg.wireguard_peer_ip);

    cJSON_AddStringToObject(root, "wifi_ssid", (const char *)SSID_Info.name);
    cJSON_AddStringToObject(root, "eth_ip", eth_ip);
    cJSON_AddStringToObject(root, "eth_mask", eth_mask);
    cJSON_AddStringToObject(root, "eth_gw", eth_gw);
    cJSON_AddNumberToObject(root, "modbus_id", Modbus.address);

    cJSON *wg = cJSON_AddObjectToObject(root, "wireguard");
    cJSON_AddBoolToObject(wg, "enable", wireguard_point.reg.wireguard_enable != 0);
    cJSON_AddBoolToObject(wg, "ready", wireguard_app_is_ready());
    cJSON_AddStringToObject(wg, "private_key", (const char *)wireguard_point.reg.wireguard_private_key);
    cJSON_AddStringToObject(wg, "peer_public_key", (const char *)wireguard_point.reg.wireguard_peer_public_key);
    cJSON_AddStringToObject(wg, "preshared_key", (const char *)wireguard_point.reg.wireguard_preshared_key);
    cJSON_AddStringToObject(wg, "local_ip", wg_local);
    cJSON_AddStringToObject(wg, "peer_ip", wg_peer);
    cJSON_AddNumberToObject(wg, "port",
                            wireguard_point.reg.wireguard_port ? wireguard_point.reg.wireguard_port : 51820);

    char device_pub[66] = {0};
    if (wireguard_point.reg.wireguard_private_key[0] != '\0' &&
        wireguard_app_public_from_private((const char *)wireguard_point.reg.wireguard_private_key,
                                          device_pub, sizeof(device_pub)) == ESP_OK) {
        cJSON_AddStringToObject(wg, "device_public_key", device_pub);
    } else {
        cJSON_AddStringToObject(wg, "device_public_key", "");
    }
    cJSON_AddBoolToObject(wg, "use_preshared_key",
                          wireguard_point.reg.wireguard_preshared_key[0] != '\0');

    return send_json_response(req, root);
}

/* POST /api/wireguard/generate_device_key */
static esp_err_t api_wg_generate_device_key_handler(httpd_req_t *req)
{
    char priv[66] = {0};
    char pub[66] = {0};
    if (wireguard_app_generate_device_keys(priv, sizeof(priv), pub, sizeof(pub)) != ESP_OK) {
        return send_json_error(req, "Key generation failed");
    }

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "private_key", priv);
    cJSON_AddStringToObject(root, "device_public_key", pub);
    return send_json_response(req, root);
}

/* POST /api/wireguard/generate_psk */
static esp_err_t api_wg_generate_psk_handler(httpd_req_t *req)
{
    char psk[66] = {0};
    if (wireguard_app_generate_psk(psk, sizeof(psk)) != ESP_OK) {
        return send_json_error(req, "PSK generation failed");
    }

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "preshared_key", psk);
    return send_json_response(req, root);
}

/* POST /api/config */
static esp_err_t api_config_post_handler(httpd_req_t *req)
{
    /* WireGuard keys make the payload larger than a short form. */
    const int buf_size = 4096;
    char *buf = calloc(1, buf_size);
    if (!buf) {
        return send_json_error(req, "Out of memory");
    }

    int received = recv_request_body(req, buf, buf_size);
    if (received <= 0) {
        free(buf);
        return send_json_error(req, "Failed to read request body");
    }
    ESP_LOGI(TAG, "POST /api/config body_len=%d", received);

    cJSON *body = cJSON_Parse(buf);
    free(buf);
    if (!body) {
        return send_json_error(req, "Invalid JSON");
    }

    cJSON *modbus_id = cJSON_GetObjectItem(body, "modbus_id");
    if (cJSON_IsNumber(modbus_id) && modbus_id->valueint >= 1 && modbus_id->valueint <= 247) {
        Modbus.address = (uint8_t)modbus_id->valueint;
        ESP_LOGI(TAG, "Updated Modbus ID to %u", Modbus.address);
    }

    cJSON *wg = cJSON_GetObjectItem(body, "wireguard");
    bool wg_changed = false;
    if (cJSON_IsObject(wg)) {
        cJSON *enable = cJSON_GetObjectItem(wg, "enable");
        if (cJSON_IsBool(enable) || cJSON_IsNumber(enable)) {
            wireguard_point.reg.wireguard_enable = cJSON_IsTrue(enable) ||
                                                   (cJSON_IsNumber(enable) && enable->valueint != 0);
            wg_changed = true;
        }

        copy_key_field(wireguard_point.reg.wireguard_private_key,
                       sizeof(wireguard_point.reg.wireguard_private_key),
                       cJSON_GetObjectItem(wg, "private_key"));
        copy_key_field(wireguard_point.reg.wireguard_peer_public_key,
                       sizeof(wireguard_point.reg.wireguard_peer_public_key),
                       cJSON_GetObjectItem(wg, "peer_public_key"));
        {
            cJSON *psk = cJSON_GetObjectItem(wg, "preshared_key");
            if (cJSON_IsString(psk)) {
                if (psk->valuestring && psk->valuestring[0]) {
                    copy_key_field(wireguard_point.reg.wireguard_preshared_key,
                                   sizeof(wireguard_point.reg.wireguard_preshared_key), psk);
                } else {
                    memset(wireguard_point.reg.wireguard_preshared_key, 0,
                           sizeof(wireguard_point.reg.wireguard_preshared_key));
                }
                wg_changed = true;
            }
        }

        cJSON *local_ip = cJSON_GetObjectItem(wg, "local_ip");
        if (cJSON_IsString(local_ip) && local_ip->valuestring && local_ip->valuestring[0]) {
            uint8_t ip[4];
            if (!parse_ipv4(local_ip->valuestring, ip)) {
                cJSON_Delete(body);
                return send_json_error(req, "Invalid local_ip");
            }
            memcpy(wireguard_point.reg.wireguard_local_ip, ip, 4);
            wg_changed = true;
        }

        cJSON *peer_ip = cJSON_GetObjectItem(wg, "peer_ip");
        if (cJSON_IsString(peer_ip) && peer_ip->valuestring && peer_ip->valuestring[0]) {
            uint8_t ip[4];
            if (!parse_ipv4(peer_ip->valuestring, ip)) {
                cJSON_Delete(body);
                return send_json_error(req, "Invalid peer_ip");
            }
            memcpy(wireguard_point.reg.wireguard_peer_ip, ip, 4);
            wg_changed = true;
        }

        cJSON *port = cJSON_GetObjectItem(wg, "port");
        if (cJSON_IsNumber(port) && port->valueint > 0 && port->valueint <= 65535) {
            wireguard_point.reg.wireguard_port = (uint16_t)port->valueint;
            wg_changed = true;
        }

        /* Mark key fields as changed when non-empty strings were provided. */
        cJSON *priv = cJSON_GetObjectItem(wg, "private_key");
        cJSON *pub = cJSON_GetObjectItem(wg, "peer_public_key");
        if ((cJSON_IsString(priv) && priv->valuestring && priv->valuestring[0]) ||
            (cJSON_IsString(pub) && pub->valuestring && pub->valuestring[0])) {
            wg_changed = true;
        }

        if (wg_changed) {
            esp_err_t save_err = save_wireguard_config_to_flash();
            ESP_LOGI(TAG, "WireGuard config save: %s enable=%u port=%u",
                     esp_err_to_name(save_err),
                     (unsigned)wireguard_point.reg.wireguard_enable,
                     (unsigned)wireguard_point.reg.wireguard_port);
            if (save_err != ESP_OK) {
                cJSON_Delete(body);
                return send_json_error(req, "Flash save failed");
            }
        }
    }

    cJSON_Delete(body);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", true);
    cJSON_AddBoolToObject(resp, "wireguard_saved", wg_changed);
    return send_json_response(req, resp);
}

esp_err_t web_api_register_handlers(httpd_handle_t server)
{
    if (!server) {
        return ESP_ERR_INVALID_ARG;
    }

    const httpd_uri_t uris[] = {
        { .uri = "/api/dashboard",  .method = HTTP_GET,  .handler = api_dashboard_get_handler,  .user_ctx = NULL },
        { .uri = "/api/live",       .method = HTTP_GET,  .handler = api_live_get_handler,       .user_ctx = NULL },
        { .uri = "/api/alarms",     .method = HTTP_GET,  .handler = api_alarms_get_handler,     .user_ctx = NULL },
        { .uri = "/api/alarms/ack", .method = HTTP_POST, .handler = api_alarms_ack_post_handler,.user_ctx = NULL },
        { .uri = "/api/history",    .method = HTTP_GET,  .handler = api_history_get_handler,    .user_ctx = NULL },
        { .uri = "/api/config",     .method = HTTP_GET,  .handler = api_config_get_handler,     .user_ctx = NULL },
        { .uri = "/api/config",     .method = HTTP_POST, .handler = api_config_post_handler,    .user_ctx = NULL },
        { .uri = "/api/wireguard/generate_device_key", .method = HTTP_POST, .handler = api_wg_generate_device_key_handler, .user_ctx = NULL },
        { .uri = "/api/wireguard/generate_psk",        .method = HTTP_POST, .handler = api_wg_generate_psk_handler,        .user_ctx = NULL },
    };

    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        esp_err_t err = httpd_register_uri_handler(server, &uris[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to register %s: %d", uris[i].uri, err);
            return err;
        }
    }

    ESP_LOGI(TAG, "Registered %u REST API handlers", (unsigned)(sizeof(uris) / sizeof(uris[0])));
    return ESP_OK;
}
