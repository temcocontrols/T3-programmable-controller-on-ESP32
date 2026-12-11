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

#include "esp_timer.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "wifi.h"
#include "flash.h"
#include "define.h"
#include "ud_str.h"
#include "user_data.h"
#include "sd_store.h"
#include "Mqtt_Handler.h"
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
"a.dash{display:block;text-align:center;padding:12px;margin:0 0 12px 0;background:#0e2a3a;border:1px solid #38bdf8;color:#38bdf8;font-weight:bold;border-radius:6px;text-decoration:none;font-size:14px}"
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

/* The hub dashboard pages are embedded from main/webui by the CMake
 * EMBED_TXTFILES rule, so no filesystem is needed. */
extern const char _binary_site_html_start[];
extern const char _binary_site_html_end[];
extern const char _binary_hub_html_start[];
extern const char _binary_hub_html_end[];

// GET /hub - AQue-style hardware dashboard (dashboard / live data / alarms)
static esp_err_t hub_get_handler(httpd_req_t *req)
{
    size_t len = (size_t)(_binary_hub_html_end - _binary_hub_html_start);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, _binary_hub_html_start, len);
}

// GET /site - legacy site dashboard, kept for the bench page
static esp_err_t site_get_handler(httpd_req_t *req)
{
    size_t len = (size_t)(_binary_site_html_end - _binary_site_html_start);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, _binary_site_html_start, len);
}

// GET /api/hub - live values for the dashboard page
static esp_err_t api_hub_get_handler(httpd_req_t *req)
{
    char ipbuf[16] = "0.0.0.0";
    esp_netif_ip_info_t ip_info = {0};
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("ETH_DEF");
    if (!netif) netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif && esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
        uint32_t a = ip_info.ip.addr;
        snprintf(ipbuf, sizeof(ipbuf), "%u.%u.%u.%u",
                 (unsigned)(a & 0xff), (unsigned)((a >> 8) & 0xff),
                 (unsigned)((a >> 16) & 0xff), (unsigned)((a >> 24) & 0xff));
    }

    int rssi = 0;
    char ssid[33] = {0};
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        rssi = ap.rssi;
        snprintf(ssid, sizeof(ssid), "%s", (char *)ap.ssid);
    }

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    uint64_t uptime = (uint64_t)(esp_timer_get_time() / 1000000);

    char buf[640];
    snprintf(buf, sizeof(buf),
             "{\"ip\":\"%s\",\"id\":%u,\"product\":%u,\"hw\":%u,\"mini_type\":%u,"
             "\"ver\":\"%d\",\"app\":\"temco-hub\",\"sig\":\"4blip\","
             "\"uptime\":%llu,\"heap\":%u,\"heap_min\":%u,\"heap_max\":%u,"
             "\"flash_size\":%u,\"reset\":%d,"
             "\"rssi\":%d,\"ssid\":\"%s\",\"temp\":null}",
             ipbuf,
             (unsigned)Modbus.address,
             (unsigned)Modbus.product_model,
             (unsigned)Modbus.hardRev,
             (unsigned)Modbus.mini_type,
             (int)SOFTREV,
             (unsigned long long)uptime,
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size(),
             (unsigned)heap_caps_get_total_size(MALLOC_CAP_INTERNAL),
             (unsigned)flash_size,
             (int)esp_reset_reason(),
             rssi, ssid);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
}

/* ---------------- HUB2 web APIs: data, alarms, SD history, MQTT config ---------------- */

extern Alarm_point alarms[MAX_ALARMS];

static void json_escape(const char *in, char *out, size_t out_len)
{
    size_t j = 0;
    if (!in) in = "";
    for (size_t i = 0; in[i] && j + 3 < out_len; i++) {
        char c = in[i];
        if (c == '"' || c == '\\') { out[j++] = '\\'; out[j++] = c; }
        else if (c == '\n' || c == '\r' || c == '\t') { out[j++] = ' '; }
        else out[j++] = c;
    }
    out[j] = 0;
}

static bool form_get(const char *body, const char *key, char *out, size_t out_len)
{
    char pat[32];
    size_t klen = strlen(key);
    if (klen + 2 > sizeof(pat)) return false;
    snprintf(pat, sizeof(pat), "%s=", key);

    const char *p = body;
    while ((p = strstr(p, pat)) != NULL) {
        if (p == body || p[-1] == '&') break;
        p++;
    }
    if (!p) return false;
    p += klen + 1;

    size_t i = 0;
    while (*p && *p != '&' && i + 1 < out_len) {
        char c = *p++;
        if (c == '+') {
            c = ' ';
        } else if (c == '%' && p[0] && p[1]) {
            char hex[3] = { p[0], p[1], 0 };
            int v = (int)strtol(hex, NULL, 16);
            if (v > 0) c = (char)v;
            p += 2;
        }
        out[i++] = c;
    }
    out[i] = 0;
    return true;
}

// GET /api/data - raw input and output values
static esp_err_t api_data_get_handler(httpd_req_t *req)
{
    char *buf = malloc(2400);
    if (!buf) return httpd_resp_send_500(req);

    int off = snprintf(buf, 2400, "{\"ins\":[");
    for (int i = 0; i < 8; i++) {
        off += snprintf(buf + off, 2400 - off, "%s{\"i\":%d,\"n\":\"IN%d\",\"v\":%u}",
                        i ? "," : "", i, i, (unsigned)input_raw[i]);
    }
    off += snprintf(buf + off, 2400 - off, "],\"outs\":[");
    for (int i = 0; i < 8; i++) {
        off += snprintf(buf + off, 2400 - off, "%s{\"i\":%d,\"n\":\"OUT%d\",\"v\":%u}",
                        i ? "," : "", i, i, (unsigned)output_raw[i]);
    }
    snprintf(buf + off, 2400 - off, "]}");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return res;
}

// GET /api/alarm - alarm table as JSON
static esp_err_t api_alarm_get_handler(httpd_req_t *req)
{
    char *buf = malloc(2400);
    if (!buf) return httpd_resp_send_500(req);

    int active = 0, restored = 0, items = 0;
    for (int i = 0; i < MAX_ALARMS; i++) {
        if (alarms[i].alarm) active++;
        else if (alarms[i].alarm_time) restored++;
    }

    int off = snprintf(buf, 2400, "{\"slots\":%d,\"active\":%d,\"restored\":%d,\"items\":[",
                       MAX_ALARMS, active, restored);
    for (int i = 0; i < MAX_ALARMS && off < 2300; i++) {
        Alarm_point *a = &alarms[i];
        if (!a->alarm && !a->alarm_time) continue;
        char msg[96];
        json_escape((const char *)a->alarm_message, msg, sizeof(msg));
        off += snprintf(buf + off, 2400 - off,
                        "%s{\"i\":%d,\"msg\":\"%s\",\"lvl\":%u,\"on\":%d,\"t\":%ld}",
                        items ? "," : "", i, msg,
                        (unsigned)a->level, (int)(a->alarm ? 1 : 0), (long)a->alarm_time);
        items++;
    }
    snprintf(buf + off, 2400 - off, "]}");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return res;
}

// GET /api/history?col=heap&n=120 - newest samples from SD card or the RAM ring
static esp_err_t api_history_get_handler(httpd_req_t *req)
{
    char qs[96] = {0};
    char col[16] = "heap";
    int n = 120;

    if (httpd_req_get_url_query_str(req, qs, sizeof(qs)) == ESP_OK) {
        httpd_query_key_value(qs, "col", col, sizeof(col));
        char nbuf[8] = {0};
        if (httpd_query_key_value(qs, "n", nbuf, sizeof(nbuf)) == ESP_OK) {
            n = atoi(nbuf);
        }
    }

    char *buf = malloc(6144);
    if (!buf) return httpd_resp_send_500(req);
    int len = sd_store_history(col, n, buf, 6144);
    if (len < 0) {
        free(buf);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"err\":\"bad column\"}");
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, buf, len);
    free(buf);
    return res;
}

// GET /api/sd - card state and capacity
static esp_err_t api_sd_get_handler(httpd_req_t *req)
{
    uint64_t total = 0, freeb = 0;
    uint16_t ctype = 0;
    bool ok = sd_store_info(&total, &freeb, &ctype);

    char buf[320];
    snprintf(buf, sizeof(buf),
             "{\"mounted\":%s,\"total_kb\":%llu,\"free_kb\":%llu,\"type\":%u,"
             "\"file\":\"/sdcard/trend.bin\",\"period_s\":30}",
             ok ? "true" : "false",
             (unsigned long long)total, (unsigned long long)freeb, (unsigned)ctype);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
}

// POST /api/sd  (format=1) - erase the card and re-create FAT
static esp_err_t api_sd_post_handler(httpd_req_t *req)
{
    char body[128] = {0};
    int ret = httpd_req_recv(req, body, sizeof(body) - 1);
    if (ret <= 0) return httpd_resp_send_500(req);

    char v[8] = {0};
    esp_err_t err = ESP_ERR_INVALID_ARG;
    if (form_get(body, "format", v, sizeof(v)) && atoi(v) == 1) {
        err = sd_store_format();
    }

    uint64_t total = 0, freeb = 0;
    uint16_t ctype = 0;
    bool ok = sd_store_info(&total, &freeb, &ctype);

    char buf[200];
    snprintf(buf, sizeof(buf),
             "{\"ok\":%s,\"err\":\"%s\",\"mounted\":%s,\"total_kb\":%llu,\"free_kb\":%llu}",
             err == ESP_OK ? "true" : "false", esp_err_to_name(err),
             ok ? "true" : "false",
             (unsigned long long)total, (unsigned long long)freeb);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
}

// GET /api/config - MQTT client configuration
static esp_err_t api_config_get_handler(httpd_req_t *req)
{
    char brk[65], us[33], cid[33], pub[65], sub[65];
    json_escape(mqtt_point.reg.broker, brk, sizeof(brk));
    json_escape(mqtt_point.reg.username, us, sizeof(us));
    json_escape(mqtt_point.reg.client_id, cid, sizeof(cid));
    json_escape(mqtt_point.reg.pub_topic, pub, sizeof(pub));
    json_escape(mqtt_point.reg.sub_topic, sub, sizeof(sub));

    char *buf = malloc(640);
    if (!buf) return httpd_resp_send_500(req);
    snprintf(buf, 640,
             "{\"enable\":%u,\"connected\":%u,\"port\":%u,\"broker\":\"%.64s\",\"username\":\"%.32s\","
             "\"has_password\":%s,\"client_id\":\"%.32s\",\"pub_topic\":\"%.64s\",\"sub_topic\":\"%.64s\"}",
             (unsigned)mqtt_point.reg.enable, (unsigned)mqtt_point.reg.connected,
             (unsigned)mqtt_point.reg.port, brk, us,
             mqtt_point.reg.password[0] ? "true" : "false", cid, pub, sub);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return res;
}

// POST /api/config - save MQTT settings to NVS and restart the client
static esp_err_t api_config_post_handler(httpd_req_t *req)
{
    char body[768];
    int ret = httpd_req_recv(req, body, sizeof(body) - 1);
    if (ret <= 0) return httpd_resp_send_500(req);
    body[ret] = 0;

    char v[96];
    if (form_get(body, "enable", v, sizeof(v))) mqtt_point.reg.enable = atoi(v) ? 1 : 0;
    if (form_get(body, "port", v, sizeof(v))) {
        int p = atoi(v);
        if (p > 0 && p < 65536) mqtt_point.reg.port = (uint16_t)p;
    }
    if (form_get(body, "broker", v, sizeof(v))) snprintf((char *)mqtt_point.reg.broker, sizeof(mqtt_point.reg.broker), "%.63s", v);
    if (form_get(body, "username", v, sizeof(v))) snprintf((char *)mqtt_point.reg.username, sizeof(mqtt_point.reg.username), "%.31s", v);
    if (form_get(body, "password", v, sizeof(v)) && v[0]) snprintf((char *)mqtt_point.reg.password, sizeof(mqtt_point.reg.password), "%.31s", v);
    if (form_get(body, "client_id", v, sizeof(v))) snprintf((char *)mqtt_point.reg.client_id, sizeof(mqtt_point.reg.client_id), "%.31s", v);
    if (form_get(body, "pub_topic", v, sizeof(v))) snprintf((char *)mqtt_point.reg.pub_topic, sizeof(mqtt_point.reg.pub_topic), "%.63s", v);
    if (form_get(body, "sub_topic", v, sizeof(v))) snprintf((char *)mqtt_point.reg.sub_topic, sizeof(mqtt_point.reg.sub_topic), "%.63s", v);

    esp_err_t err = save_mqtt_config_to_flash();
    Mqtt_Handler_Apply_Config();

    ESP_LOGI(TAG, "MQTT config from web: enable=%u broker=%s:%u save=%s",
             (unsigned)mqtt_point.reg.enable, (char *)mqtt_point.reg.broker,
             (unsigned)mqtt_point.reg.port, esp_err_to_name(err));

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, err == ESP_OK ? "{\"ok\":true}" : "{\"ok\":false}");
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(600));
    esp_restart();
}

// POST /api/restart
static esp_err_t api_restart_post_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    xTaskCreate(restart_task, "hub_restart", 3072, NULL, 5, NULL);
    return ESP_OK;
}

// GET /status - device identity, the string the bench check greps for
static esp_err_t status_get_handler(httpd_req_t *req)
{
    char ipbuf[16] = "0.0.0.0";
    esp_netif_ip_info_t ip_info = {0};
    esp_netif_t *eth = esp_netif_get_handle_from_ifkey("ETH_DEF");
    if (!eth) eth = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (eth && esp_netif_get_ip_info(eth, &ip_info) == ESP_OK) {
        uint32_t a = ip_info.ip.addr; /* little endian on lwip */
        snprintf(ipbuf, sizeof(ipbuf), "%u.%u.%u.%u",
                 (unsigned)(a & 0xff), (unsigned)((a >> 8) & 0xff),
                 (unsigned)((a >> 16) & 0xff), (unsigned)((a >> 24) & 0xff));
    }

    char buf[256];
    snprintf(buf, sizeof(buf),
             "{\"ip\":\"%s\",\"id\":%u,\"product\":%u,\"hw\":%u,"
             "\"mini_type\":%u,\"ver\":\"%d\",\"app\":\"%s\","
             "\"sig\":\"4blip\",\"ui\":\"/hub\"}",
             ipbuf,
             (unsigned)Modbus.address,
             (unsigned)Modbus.product_model,
             (unsigned)Modbus.hardRev,
             (unsigned)Modbus.mini_type,
             (int)SOFTREV,
             "temco-hub");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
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
             "\"ver\":\"%s\",\"app\":\"%s\",\"ui\":\"/hub\"}",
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
    // 15 handlers in this file plus 5 to 6 from the read-only API
    // (/metrics, /api/v1/query, query_range, labels, series).
    config.max_uri_handlers = 24;
    config.max_open_sockets = 5;
    config.lru_purge_enable = true;
    config.backlog_conn = 2;
    // The API builds its JSON on the httpd task and serves PSRAM-sized bodies, so
    // it needs more than the 4 KB default stack.
    config.stack_size = 8192;

    ESP_LOGE(TAG, "Starting HTTP Web Server on port %d", config.server_port);
    esp_err_t start_err = httpd_start(&server, &config);
    if (start_err != ESP_OK) {
        /* Low-memory fallback: fewer sockets, same handlers. */
        ESP_LOGE(TAG, "httpd_start failed (%s); retry with 3 sockets", esp_err_to_name(start_err));
        config.max_open_sockets = 3;
        config.backlog_conn = 1;
        start_err = httpd_start(&server, &config);
        ESP_LOGE(TAG, "httpd_start retry: %s", esp_err_to_name(start_err));
    }
    if (start_err == ESP_OK && server) {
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

        httpd_uri_t hub_uri = {
            .uri       = "/hub",
            .method    = HTTP_GET,
            .handler   = hub_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &hub_uri);

        httpd_uri_t status_uri = {
            .uri       = "/status",
            .method    = HTTP_GET,
            .handler   = status_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &status_uri);

        httpd_uri_t site_uri = {
            .uri       = "/site",
            .method    = HTTP_GET,
            .handler   = site_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &site_uri);

        httpd_uri_t api_hub_uri = {
            .uri       = "/api/hub",
            .method    = HTTP_GET,
            .handler   = api_hub_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_hub_uri);

        httpd_uri_t api_data_uri = {
            .uri       = "/api/data",
            .method    = HTTP_GET,
            .handler   = api_data_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_data_uri);

        httpd_uri_t api_alarm_uri = {
            .uri       = "/api/alarm",
            .method    = HTTP_GET,
            .handler   = api_alarm_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_alarm_uri);

        httpd_uri_t api_hist_uri = {
            .uri       = "/api/history",
            .method    = HTTP_GET,
            .handler   = api_history_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_hist_uri);

        httpd_uri_t api_sd_get_uri = {
            .uri       = "/api/sd",
            .method    = HTTP_GET,
            .handler   = api_sd_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_sd_get_uri);

        httpd_uri_t api_sd_post_uri = {
            .uri       = "/api/sd",
            .method    = HTTP_POST,
            .handler   = api_sd_post_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_sd_post_uri);

        httpd_uri_t api_cfg_get_uri = {
            .uri       = "/api/config",
            .method    = HTTP_GET,
            .handler   = api_config_get_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_cfg_get_uri);

        httpd_uri_t api_cfg_post_uri = {
            .uri       = "/api/config",
            .method    = HTTP_POST,
            .handler   = api_config_post_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_cfg_post_uri);

        httpd_uri_t api_restart_uri = {
            .uri       = "/api/restart",
            .method    = HTTP_POST,
            .handler   = api_restart_post_handler,
            .user_ctx  = NULL
        };
        httpd_register_uri_handler(server, &api_restart_uri);

        // The read-only API registers on this handle rather than starting its own
        // server. One owner of port 80, so the five-page UI, the config page,
        // /metrics and /api/v1/* all answer on the same origin. Registration is
        // idempotent, so a reconnect that restarts this server simply re-registers.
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
