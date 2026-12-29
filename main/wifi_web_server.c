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
#include "esp_random.h"
#include "mdns.h"
#include "nvs.h"

#include "wifi.h"
#include "flash.h"
#include "wifi_web_server.h"
#include "define.h"

#define SETUP_KEY_LEN       12
#define SETUP_KEY_NVS_KEY   "SETUP_AP_KEY"

static const char *TAG = "WIFI_WEB";
static httpd_handle_t server = NULL;
static bool mdns_initialized = false;

// Small, minimal HTML webpage for Wi-Fi credentials configuration
static const char INDEX_HTML[] =
"<!DOCTYPE html><html><head><meta charset='UTF-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1.0'>"
"<title>T3 Wi-Fi Setup</title>"
"<style>"
"body{font-family:sans-serif;background:#121212;color:#fff;margin:0;padding:20px;display:flex;justify-content:center}"
".box{background:#1e1e1e;padding:20px;border-radius:10px;width:100%;max-width:320px;box-shadow:0 4px 10px rgba(0,0,0,0.5)}"
"h3{margin-top:0;color:#38bdf8;text-align:center}"
"label{font-size:12px;color:#aaa;display:block;margin-top:10px}"
"input,select{width:100%;padding:10px;margin-top:4px;background:#2a2a2a;border:1px solid #444;color:#fff;border-radius:5px;box-sizing:border-box}"
"button{width:100%;padding:10px;margin-top:15px;background:#38bdf8;border:none;color:#000;font-weight:bold;border-radius:5px;cursor:pointer}"
"button.scan{background:#444;color:#fff;margin-top:5px}"
"#status{margin-top:10px;font-size:13px;text-align:center;color:#4ade80}"
"</style></head><body>"
"<div class='box'>"
"<h3>T3 Wi-Fi Setup</h3>"
"<button class='scan' onclick='scan()'>Scan Wi-Fi</button>"
"<label>Available Networks</label>"
"<select id='net' onchange='document.getElementById(\"ssid\").value=this.value'><option value=''>-- Select Network --</option></select>"
"<form id='f' onsubmit='save(event)'>"
"<label>SSID</label><input type='text' id='ssid' name='ssid' required>"
"<label>Password</label><input type='password' id='pass' name='password'>"
"<label>Device Setup Key</label><input type='password' id='key' name='setup_key' required>"
"<button type='submit'>Save & Connect</button>"
"</form>"
"<div id='status'></div>"
"</div>"
"<script>"
"function scan(){"
"document.getElementById('status').innerText='Scanning...';"
"fetch('/scan').then(r=>r.json()).then(d=>{"
"let s=document.getElementById('net');s.innerHTML='<option value=\"\">-- Select Network --</option>';"
"if(d.networks){d.networks.forEach(n=>{let o=document.createElement('option');o.value=n;o.innerText=n;s.appendChild(o);});}"
"document.getElementById('status').innerText='Scan complete';"
"}).catch(()=>document.getElementById('status').innerText='Scan failed');"
"}"
"function save(e){"
"e.preventDefault();"
"document.getElementById('status').innerText='Saving...';"
"let body='ssid='+encodeURIComponent(document.getElementById('ssid').value)+'&password='+encodeURIComponent(document.getElementById('pass').value)+'&setup_key='+encodeURIComponent(document.getElementById('key').value);"
"fetch('/save',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body})"
".then(r=>r.text().then(t=>document.getElementById('status').innerText=t=='INVALID_SETUP_KEY'?'Rejected: check the device setup key':'Saved! Device rebooting...'))"
".catch(()=>document.getElementById('status').innerText='Done');"
"}"
"</script></body></html>";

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

static int setup_key_load_or_create(char *key, size_t key_size)
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    nvs_handle_t handle;
    size_t len = key_size;

    if (key_size < SETUP_KEY_LEN + 1) return 0;
    memset(key, 0, key_size);

    if (nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return 0;
    }
    if (nvs_get_str(handle, SETUP_KEY_NVS_KEY, key, &len) == ESP_OK && strlen(key) == SETUP_KEY_LEN) {
        nvs_close(handle);
        return 1;
    }

    // Called only after esp_wifi_start(), so the RF subsystem feeds the hardware RNG.
    uint8_t raw[SETUP_KEY_LEN];
    esp_fill_random(raw, sizeof(raw));
    for (int i = 0; i < SETUP_KEY_LEN; i++) {
        key[i] = alphabet[raw[i] & 0x1f];
    }
    key[SETUP_KEY_LEN] = '\0';
    memset(raw, 0, sizeof(raw));

    if (nvs_set_str(handle, SETUP_KEY_NVS_KEY, key) != ESP_OK || nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        memset(key, 0, key_size);
        return 0;
    }
    nvs_close(handle);
    ESP_LOGW(TAG, "Generated device setup key: %s", key);
    return 1;
}

static int setup_key_equals(const char *a, const char *b)
{
    size_t la = strlen(a);
    size_t lb = strlen(b);
    unsigned char diff = (unsigned char)(la != lb);
    for (size_t i = 0; i < la && i < lb; i++) {
        diff |= (unsigned char)(a[i] ^ b[i]);
    }
    return la > 0 && diff == 0;
}

// Start SoftAP mode (SSID: T3_Admin, WPA2 passphrase: per-device setup key kept in NVS)
esp_err_t wifi_start_softap(void)
{
    char key[SETUP_KEY_LEN + 1];
    if (!setup_key_load_or_create(key, sizeof(key))) {
        ESP_LOGE(TAG, "No device setup key available; SoftAP not started");
        return ESP_FAIL;
    }

    wifi_mode_t mode;
    if (esp_wifi_get_mode(&mode) == ESP_OK && (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA)) {
        // The Wi-Fi driver persists AP config in NVS, so a running AP may still carry an older passphrase.
        wifi_config_t current;
        if (esp_wifi_get_config(WIFI_IF_AP, &current) == ESP_OK &&
            current.ap.authmode == WIFI_AUTH_WPA_WPA2_PSK &&
            strncmp((const char *)current.ap.password, key, sizeof(current.ap.password)) == 0) {
            memset(key, 0, sizeof(key));
            return ESP_OK;
        }
    }

    esp_netif_t *ap_netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!ap_netif) {
        ap_netif = esp_netif_create_default_wifi_ap();
    }

    wifi_config_t wifi_ap_config = {
        .ap = {
            .ssid = "T3_Admin",
            .ssid_len = strlen("T3_Admin"),
            .channel = 1,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK,
            .max_connection = 4,
        },
    };
    memcpy(wifi_ap_config.ap.password, key, SETUP_KEY_LEN);
    memset(key, 0, sizeof(key));

    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &wifi_ap_config);
    memset(&wifi_ap_config, 0, sizeof(wifi_ap_config));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SoftAP config failed: %d", err);
        return err;
    }
    ESP_LOGI(TAG, "SoftAP started. SSID: T3_Admin (passphrase: device setup key)");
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
    esp_retboot();
}

// GET /
static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

// GET /scan
static esp_err_t scan_get_handler(httpd_req_t *req)
{
    // Small delay to let Wi-Fi radio settle before first scan
    vTaskDelay(pdMS_TO_TICKS(500));

    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true
    };

    esp_err_t scan_err = esp_wifi_scan_start(&scan_config, true);
    if (scan_err != ESP_OK) {
        // Retry once after a short delay
        vTaskDelay(pdMS_TO_TICKS(1000));
        scan_err = esp_wifi_scan_start(&scan_config, true);
    }

    uint16_t ap_count = 0;
    esp_wifi_scan_get_ap_num(&ap_count);
    if (ap_count > 10) ap_count = 10;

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
    for (int i = 0; i < ap_count; i++) {
        offset += snprintf(buf + offset, 1024 - offset, "%s\"%s\"", (i == 0) ? "" : ",", (char*)ap_info[i].ssid);
    }
    snprintf(buf + offset, 1024 - offset, "]}");

    free(ap_info);

    httpd_resp_set_type(req, "application/json");
    esp_err_t res = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return res;
}

// Copy the value of "name=" from an x-www-form-urlencoded body, stopping at '&'.
static void form_field(const char *body, const char *name, char *out, size_t out_size)
{
    size_t name_len = strlen(name);
    const char *p = body;

    out[0] = '\0';
    while (p && *p) {
        if (strncmp(p, name, name_len) == 0 && p[name_len] == '=') {
            p += name_len + 1;
            size_t n = strcspn(p, "&");
            if (n > out_size - 1) n = out_size - 1;
            memcpy(out, p, n);
            out[n] = '\0';
            return;
        }
        p = strchr(p, '&');
        if (p) p++;
    }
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
    char given_key[SETUP_KEY_LEN + 8] = {0};
    char device_key[SETUP_KEY_LEN + 1];

    form_field(content, "setup_key", given_key, sizeof(given_key));
    if (!setup_key_load_or_create(device_key, sizeof(device_key)) ||
        !setup_key_equals(given_key, device_key)) {
        memset(device_key, 0, sizeof(device_key));
        memset(content, 0, sizeof(content));
        httpd_resp_sendstr(req, "INVALID_SETUP_KEY");
        return ESP_OK;
    }
    memset(device_key, 0, sizeof(device_key));

    form_field(content, "ssid", ssid, sizeof(ssid));
    form_field(content, "password", password, sizeof(password));
    memset(content, 0, sizeof(content));

    // URL decode basic space '+'
    for (char *c = ssid; *c; c++) if (*c == '+') *c = ' ';
    for (char *c = password; *c; c++) if (*c == '+') *c = ' ';

    wifi_web_save_credentials(ssid, password);
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

// Start HTTP Web Server
esp_err_t wifi_web_server_start(void)
{
    if (server) return ESP_OK;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 8;
    config.lru_purge_enable = true;

    ESP_LOGE(TAG, "Starting HTTP Web Server on port %d", config.server_port);
    if (httpd_start(&server, &config) == ESP_OK) {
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

        return ESP_OK;
    }

    ESP_LOGE(TAG, "Failed to start HTTP Web Server!");
    return ESP_FAIL;
}

// Stop HTTP Web Server
void wifi_web_server_stop(void)
{
    if (server) {
        httpd_stop(server);
        server = NULL;
        ESP_LOGE(TAG, "HTTP Web Server stopped.");
    }
}
