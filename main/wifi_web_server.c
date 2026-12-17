#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "mdns.h"

#include "wifi.h"
#include "flash.h"
#include "define.h"
#include "wifi_web_server.h"
#include "dynamic_display_api.h"
#include "web_api.h"

static const char *TAG = "WIFI_WEB";
static httpd_handle_t server = NULL;
static bool mdns_initialized = false;
static bool server_starting = false;

/* Embedded five-page SPA (main/web_ui/index.html) */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

// Initialize mDNS service (accessible via http://tstat.local)
void init_mdns_service(void)
{
    if (mdns_initialized) return;

    esp_err_t err = mdns_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS Init failed: %d", err);
        return;
    }

    mdns_hostname_set("tstat");
    mdns_instance_name_set("Temco TStat Controller");
    mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);

    mdns_initialized = true;
    ESP_LOGE(TAG, "mDNS initialized. Hostname: http://tstat.local");
}

// Start SoftAP mode (SSID: T3_Admin, Password: T3_Admin)
esp_err_t wifi_start_softap(void)
{
    esp_netif_t *ap_netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!ap_netif) {
        ap_netif = esp_netif_create_default_wifi_ap();
        if (ap_netif == NULL) {
            ESP_LOGE(TAG, "Failed to create SoftAP netif");
            return ESP_FAIL;
        }
    }

    wifi_config_t wifi_ap_config = {
        .ap = {
            .ssid = "T3_Admin",
            .password = "T3_Admin",
            .ssid_len = strlen("T3_Admin"),
            .channel = 1,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK,
            .max_connection = 4,
        },
    };

    /* Always re-apply SoftAP config (do not early-return) so T3_Admin stays correct */
    esp_err_t ret = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_mode(APSTA) failed: %s", esp_err_to_name(ret));
        return ret;
    }
    ret = esp_wifi_set_config(WIFI_IF_AP, &wifi_ap_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_config(AP) failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "SoftAP started. SSID: T3_Admin, Password: T3_Admin, URL: http://192.168.4.1");
    return ESP_OK;
}

// Save credentials and reboot
void wifi_web_save_credentials(const char *ssid, const char *password)
{
    if (!ssid || strlen(ssid) == 0) return;

    memset(SSID_Info.name, 0, sizeof(SSID_Info.name));
    memset(SSID_Info.password, 0, sizeof(SSID_Info.password));

    strncpy(SSID_Info.name, ssid, sizeof(SSID_Info.name) - 1);
    if (password) {
        strncpy(SSID_Info.password, password, sizeof(SSID_Info.password) - 1);
    }
    SSID_Info.MANUEL_EN = 1;

    save_wifi_info();
    ESP_LOGE(TAG, "Wi-Fi credentials saved. SSID: %s. Rebooting in 2s...", SSID_Info.name);

    // Delay then reboot so flash write completes
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
}

// GET /
static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    const size_t html_len = (size_t)(index_html_end - index_html_start);
    return httpd_resp_send(req, (const char *)index_html_start, html_len);
}

// GET /scan
static esp_err_t scan_get_handler(httpd_req_t *req)
{
    /* Same flow as tstat11-hub-integration (APSTA SoftAP already active) */
    vTaskDelay(pdMS_TO_TICKS(500));

    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true
    };

    esp_err_t scan_err = esp_wifi_scan_start(&scan_config, true);
    if (scan_err != ESP_OK) {
        ESP_LOGW(TAG, "WiFi scan failed: %s; retrying", esp_err_to_name(scan_err));
        vTaskDelay(pdMS_TO_TICKS(1000));
        scan_err = esp_wifi_scan_start(&scan_config, true);
    }
    if (scan_err != ESP_OK) {
        ESP_LOGE(TAG, "WiFi scan failed after retry: %s", esp_err_to_name(scan_err));
    }

    uint16_t ap_count = 0;
    esp_wifi_scan_get_ap_num(&ap_count);
    ESP_LOGI(TAG, "WiFi scan found %u APs", (unsigned)ap_count);
    if (ap_count > 10) {
        ap_count = 10;
    }

    wifi_ap_record_t *ap_info = malloc(sizeof(wifi_ap_record_t) * (ap_count > 0 ? ap_count : 1));
    if (!ap_info) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    if (ap_count > 0) {
        esp_wifi_scan_get_ap_records(&ap_count, ap_info);
    }

    char *buf = malloc(1024);
    if (!buf) {
        free(ap_info);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    int offset = snprintf(buf, 1024, "{\"networks\":[");
    int listed = 0;
    for (int i = 0; i < ap_count; i++) {
        if (ap_info[i].ssid[0] == '\0') {
            continue;
        }
        offset += snprintf(buf + offset, 1024 - offset, "%s\"%s\"",
                           (listed == 0) ? "" : ",", (char *)ap_info[i].ssid);
        listed++;
    }
    snprintf(buf + offset, 1024 - offset, "]}");
    ESP_LOGI(TAG, "WiFi scan returning %d networks", listed);

    free(ap_info);

    httpd_resp_set_type(req, "application/json");
    esp_err_t res = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return res;
}

// POST /save
static esp_err_t save_post_handler(httpd_req_t *req)
{
    char content[256] = {0};
    int ret = httpd_req_recv(req, content, sizeof(content) - 1);
    if (ret <= 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    char ssid[64] = {0};
    char password[32] = {0};

    char *s = strstr(content, "ssid=");
    if (s) {
        s += 5;
        char *end = strchr(s, '&');
        if (end) {
            int len = end - s;
            if (len > 63) len = 63;
            strncpy(ssid, s, len);
        } else {
            strncpy(ssid, s, 63);
        }
    }

    char *p = strstr(content, "password=");
    if (p) {
        p += 9;
        strncpy(password, p, 31);
    }

    // URL decode basic space '+'
    for (char *c = ssid; *c; c++) if (*c == '+') *c = ' ';
    for (char *c = password; *c; c++) if (*c == '+') *c = ' ';

    wifi_web_save_credentials(ssid, password);
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static void log_web_ui_urls(void)
{
    ESP_LOGE(TAG, "Web UI ready: http://%u.%u.%u.%u/  (or http://tstat.local/)",
             SSID_Info.ip_addr[0], SSID_Info.ip_addr[1],
             SSID_Info.ip_addr[2], SSID_Info.ip_addr[3]);
    ESP_LOGE(TAG, "SoftAP fallback (only if T3_Admin is up): http://192.168.4.1/");
}

// Start HTTP Web Server (five-page UI + shared dynamic display API)
esp_err_t wifi_web_server_start(void)
{
    if (server) {
        log_web_ui_urls();
        return ESP_OK;
    }
    if (server_starting) {
        return ESP_OK;
    }
    server_starting = true;

    /* Ensure port 80 is free (standalone dynamic_display may own it). */
    dynamic_display_api_stop();
    vTaskDelay(pdMS_TO_TICKS(200));

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    /* Web UI (10) + dynamic display (~18) handlers */
    config.max_uri_handlers = 32;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.backlog_conn = 2;
    config.stack_size = 8192; /* WireGuard config JSON + cJSON needs more stack */
    config.uri_match_fn = httpd_uri_match_wildcard;

    ESP_LOGE(TAG, "Starting HTTP Web Server on port %d", config.server_port);

    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 3; attempt++) {
        err = httpd_start(&server, &config);
        if (err == ESP_OK) {
            break;
        }
        ESP_LOGW(TAG, "httpd_start attempt %d failed: %s", attempt + 1, esp_err_to_name(err));
        dynamic_display_api_stop();
        vTaskDelay(pdMS_TO_TICKS(300));
    }

    if (err != ESP_OK || !server) {
        ESP_LOGE(TAG, "Failed to start HTTP Web Server!");
        server = NULL;
        server_starting = false;
        return ESP_FAIL;
    }

    httpd_uri_t root_uri = {
        .uri       = "/",
        .method    = HTTP_GET,
        .handler   = root_get_handler,
        .user_ctx  = NULL
    };
    httpd_register_uri_handler(server, &root_uri);

    httpd_uri_t scan_uri = {
        .uri       = "/scan",
        .method    = HTTP_GET,
        .handler   = scan_get_handler,
        .user_ctx  = NULL
    };
    httpd_register_uri_handler(server, &scan_uri);

    httpd_uri_t save_uri = {
        .uri       = "/save",
        .method    = HTTP_POST,
        .handler   = save_post_handler,
        .user_ctx  = NULL
    };
    httpd_register_uri_handler(server, &save_uri);

    web_api_register_handlers(server);

    if (Modbus.mini_type == MINI_TSTAT11) {
        if (dynamic_display_api_register_handlers(server) != ESP_OK) {
            ESP_LOGW(TAG, "Dynamic display API attach failed (Web UI still available)");
        }
    }

    server_starting = false;
    log_web_ui_urls();
    return ESP_OK;
}

// Stop HTTP Web Server
void wifi_web_server_stop(void)
{
    if (server) {
        dynamic_display_api_stop(); /* detach shared handlers only */
        httpd_stop(server);
        server = NULL;
        server_starting = false;
        ESP_LOGE(TAG, "HTTP Web Server stopped.");
    }
}

static void wifi_web_server_start_task(void *arg)
{
    (void)arg;
    /* Let STA netif settle after GOT_IP before binding. */
    vTaskDelay(pdMS_TO_TICKS(500));
    wifi_web_server_start();
    vTaskDelete(NULL);
}

void wifi_web_server_start_deferred(void)
{
    xTaskCreate(wifi_web_server_start_task, "web_ui_start", 4096, NULL, 5, NULL);
}
