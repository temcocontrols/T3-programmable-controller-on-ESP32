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
#include "fw_rev.h"
#include "wifi_web_server.h"
#include "dynamic_display_api.h"
#include "HUB_Module/hub_api.h"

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
"a.dash{display:block;width:100%;padding:10px;margin-top:12px;background:#0e2a3a;border:1px solid #38bdf8;color:#7dd3fc;font-weight:bold;border-radius:5px;text-decoration:none;text-align:center;box-sizing:border-box}"
"#status{margin-top:10px;font-size:13px;text-align:center;color:#4ade80}"
"</style></head><body>"
"<div class='box'>"
"<h3>T3 Wi-Fi Setup</h3>"
"<a class='dash' href='/hub'>Open Hub Dashboard</a>"
"<button class='scan' onclick='scan()'>Scan Wi-Fi</button>"
"<label>Available Networks</label>"
"<select id='net' onchange='document.getElementById(\"ssid\").value=this.value'><option value=''>-- Select Network --</option></select>"
"<form id='f' onsubmit='save(event)'>"
"<label>SSID</label><input type='text' id='ssid' name='ssid' required>"
"<label>Password</label><input type='password' id='pass' name='password'>"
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
"let body='ssid='+encodeURIComponent(document.getElementById('ssid').value)+'&password='+encodeURIComponent(document.getElementById('pass').value);"
"fetch('/save',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body})"
".then(r=>r.text()).then(t=>document.getElementById('status').innerText='Saved! Device rebooting...')"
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
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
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

// GET /status - who is this board? For a technician with a browser and no T3000.
// The revision and the build string come from fw_rev.c, the same source the
// registers and the first line of the boot log use.
// Site dashboard. Served from the image itself, not from a file system, so it
// cannot be lost or half-written, and it costs one read-only page rather than a
// second copy of the point model. The page calls /status and /api/v1/* on the
// same origin, so there is no CORS setup and no separate web server.
extern const char _binary_site_html_start[];
extern const char _binary_site_html_end[];

static esp_err_t hub_page_get_handler(httpd_req_t *req)
{
    size_t len = (size_t)(_binary_site_html_end - _binary_site_html_start);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, _binary_site_html_start, len);
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    char buf[256];
    char ip[16];

    // Start from the configured address. A hub on the wired path has no netif
    // entry here, and the configured address is still the useful answer.
    snprintf(ip, sizeof(ip), "%u.%u.%u.%u",
             Modbus.ip_addr[0], Modbus.ip_addr[1], Modbus.ip_addr[2], Modbus.ip_addr[3]);

    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif == NULL) {
        netif = esp_netif_get_handle_from_ifkey("ETH_DEF");
    }
    if (netif != NULL) {
        esp_netif_ip_info_t ip_info;
        if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK && ip_info.ip.addr != 0) {
            snprintf(ip, sizeof(ip), IPSTR, IP2STR(&ip_info.ip));
        }
    }

    snprintf(buf, sizeof(buf),
             "{\"ip\":\"%s\",\"id\":%u,\"product\":%u,\"hw\":%u,\"mini_type\":%u,"
             "\"ver\":\"%s\",\"app\":\"%s\",\"sig\":\"plc-4blip\",\"ui\":\"/hub\"}",
             ip,
             (unsigned)Modbus.address,
             (unsigned)Modbus.product_model,
             (unsigned)Modbus.hardRev,
             (unsigned)Modbus.mini_type,
             fw_rev_text(),
             fw_rev_full());

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
}

// Start HTTP Web Server
esp_err_t wifi_web_server_start(void)
{
    if (server) return ESP_OK;

    if (Modbus.mini_type == MINI_TSTAT11)
        dynamic_display_api_stop();

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    // Room for this file's three handlers plus the read-only API's five
    // (/metrics, /api/v1/query, query_range, labels, series) and the small
    // additions that come after them. Eight was exactly the old three plus five,
    // with no space left for anything.
    config.max_uri_handlers = 16;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.backlog_conn = 2;
    // The API builds its JSON on the httpd task and serves PSRAM-sized bodies, so
    // it needs more than the 4 KB default stack.
    config.stack_size = 8192;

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

        httpd_uri_t status_uri = {
            .uri       = "/status",
            .method    = HTTP_GET,
            .handler   = status_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &status_uri);

        httpd_uri_t hub_page_uri = {
            .uri       = "/hub",
            .method    = HTTP_GET,
            .handler   = hub_page_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &hub_page_uri);

        // The read-only API registers on this handle rather than starting its own
        // server. One owner of port 80, so the config page, /metrics and
        // /api/v1/* all answer on the same origin. Registration is idempotent, so
        // a reconnect that restarts this server simply re-registers.
        esp_err_t api_err = hub_api_attach(server);
        if (api_err != ESP_OK) {
            ESP_LOGE(TAG, "hub api attach failed: %s", esp_err_to_name(api_err));
        }

        return ESP_OK;
    }

    ESP_LOGE(TAG, "Failed to start HTTP Web Server!");
    return ESP_FAIL;
}

/* A hub with the W5500 populated never takes the path that starts this server.
 * Both of its call sites in wifi.c are WiFi events: SoftAP when there are no
 * credentials, and the connect or fail branches of the station. A wired hub has
 * neither, so it answers Modbus on 502 and serves nothing else, which is
 * exactly the set of surfaces the PLC image is meant to add to the site.
 *
 * Seen in the office: a PROJECT_HUB on the wire, identity registers readable,
 * port 502 open, port 80 closed. Started from the Ethernet address instead, and
 * started directly as well because the address may already be up by the time
 * this runs. */
static void eth_got_ip_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        ESP_LOGI(TAG, "Ethernet address up: starting the web server");
        wifi_web_server_start();
    }
}

esp_err_t wifi_web_server_watch_ethernet(void)
{
    esp_err_t ret = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_ETH_GOT_IP,
                                                        eth_got_ip_handler, NULL, NULL);
    if (ret != ESP_OK) {
        /* Not fatal: the direct start below still brings the server up. What is
         * lost is recovery from a link bounce. */
        ESP_LOGE(TAG, "ETH address handler register failed: %s", esp_err_to_name(ret));
    }
    return wifi_web_server_start();
}

// Stop HTTP Web Server
void wifi_web_server_stop(void)
{
    if (server) {
        httpd_stop(server);
        server = NULL;
        ESP_LOGE(TAG, "HTTP Web Server stopped.");
    }
    if (Modbus.mini_type == MINI_TSTAT11)
    {
        vTaskDelay(pdMS_TO_TICKS(100)); // Small delay to ensure server stops before starting dynamic display API
        dynamic_display_api_start();
    }
}
