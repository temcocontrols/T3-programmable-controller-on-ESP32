/* T3 hub probe / bootstrapper.
 *
 * Small enough to sit in the spare app slot.  Brings the W5500 wired LAN up on
 * a fixed address, serves the real hardware facts over HTTP and shows the Temco
 * heartbeat: steady beat, then four quick blips every 8 s.
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_timer.h"
#include "esp_partition.h"
#include "esp_ota_ops.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_eth.h"
#include "esp_eth_driver.h"
#include "esp_http_server.h"
#include "driver/gpio.h"
#include "lwip/inet.h"
#include "lwip/ip_addr.h"

#include "hub_w5500.h"

#define LED_HEART ((gpio_num_t)23)

static const char *TAG = "probe";
static esp_eth_handle_t s_eth = NULL;
static esp_netif_t *s_netif = NULL;

/* ---------- heartbeat: steady beat, four quick blips every 8 s ---------- */
static void led_task(void *arg)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << LED_HEART),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = 0, .pull_down_en = 0, .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);

    uint8_t st = 0;
    uint32_t beats = 0;
    for (;;) {
        st++;
        if (st == 5)  gpio_set_level(LED_HEART, 1);
        if (st == 10) {
            gpio_set_level(LED_HEART, 0);
            st = 0;
            beats++;
            if (beats % 16 == 0) {           /* 16 beats = 8 s */
                for (int i = 0; i < 4; i++) {
                    gpio_set_level(LED_HEART, 1); vTaskDelay(pdMS_TO_TICKS(60));
                    gpio_set_level(LED_HEART, 0); vTaskDelay(pdMS_TO_TICKS(60));
                }
                vTaskDelay(pdMS_TO_TICKS(200));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

/* ---------------------------- HTTP ---------------------------- */
static const char *part_type_name(esp_partition_type_t t)
{
    switch (t) {
    case ESP_PARTITION_TYPE_APP:  return "app";
    case ESP_PARTITION_TYPE_DATA: return "data";
    default: return "?";
    }
}

static esp_err_t probe_get(httpd_req_t *req)
{
    static char buf[3072];
    esp_chip_info_t chip;
    esp_chip_info(&chip);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    const esp_partition_t *boot = esp_ota_get_boot_partition();
    const esp_partition_t *run  = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);

    int len = 0;
    len += snprintf(buf + len, sizeof(buf) - len,
        "{\"app\":\"t3probe\",\"build\":\"" __DATE__ " " __TIME__ "\","
        "\"uptime_s\":%lld,\"reset\":%d,"
        "\"chip\":{\"model\":%d,\"cores\":%d,\"rev\":%d},"
        "\"flash_size\":%lu,\"free_heap\":%lu,\"min_heap\":%lu,"
        "\"boot\":\"%s\",\"running\":\"%s\",\"next\":\"%s\",\"partitions\":[",
        esp_timer_get_time() / 1000000LL,
        (int)esp_reset_reason(),
        (int)chip.model, chip.cores, chip.revision,
        (unsigned long)flash_size,
        (unsigned long)esp_get_free_heap_size(),
        (unsigned long)esp_get_minimum_free_heap_size(),
        boot ? boot->label : "none", run ? run->label : "none",
        next ? next->label : "none");

    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY,
                                                     ESP_PARTITION_SUBTYPE_ANY, NULL);
    bool first = true;
    while (it != NULL && len < (int)sizeof(buf) - 120) {
        const esp_partition_t *p = esp_partition_get(it);
        len += snprintf(buf + len, sizeof(buf) - len,
            "%s{\"n\":\"%s\",\"t\":\"%s\",\"st\":%d,\"o\":%lu,\"s\":%lu}",
            first ? "" : ",", p->label, part_type_name(p->type),
            (int)p->subtype, (unsigned long)p->address, (unsigned long)p->size);
        first = false;
        it = esp_partition_next(it);
    }
    esp_partition_iterator_release(it);
    len += snprintf(buf + len, sizeof(buf) - len, "]}");

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, len);
}

static esp_err_t root_get(httpd_req_t *req)
{
    const char *page =
        "<!DOCTYPE html><html><head><meta charset='utf-8'><title>T3 probe</title>"
        "<style>body{font-family:sans-serif;background:#121212;color:#eee;padding:24px}"
        "h1{font-size:20px}pre{background:#1e1e1e;padding:16px;border-radius:8px;"
        "white-space:pre-wrap}</style></head><body>"
        "<h1>Temco T3 probe</h1><p>Four quick blips every 8 s on the heartbeat LED.</p>"
        "<pre id='o'>loading...</pre><script>fetch('/probe').then(r=>r.text())"
        ".then(t=>{document.getElementById('o').textContent=JSON.stringify(JSON.parse(t),null,2)})"
        "</script></body></html>";
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t reboot_get(httpd_req_t *req)
{
    httpd_resp_sendstr(req, "rebooting");
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_restart();
    return ESP_OK;
}

/* POST the app image here.  The image is written into the factory slot when
 * that slot is not the one we run from, so a large app can be pushed from a
 * small bootstrap image.  */
static esp_err_t install_post(httpd_req_t *req)
{
    static char msg[256];
    static uint8_t buf[1024];
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *tgt = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);

    if (tgt && tgt == run) tgt = NULL;
    if (!tgt) tgt = esp_ota_get_next_update_partition(NULL);
    if (!tgt) {
        snprintf(msg, sizeof(msg), "{\"ok\":false,\"err\":\"no target slot\"}");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, msg);
    }

    size_t total = req->content_len;
    if (total == 0 || total > tgt->size) {
        snprintf(msg, sizeof(msg),
                 "{\"ok\":false,\"err\":\"image %u does not fit %s (%u)\"}",
                 (unsigned)total, tgt->label, (unsigned)tgt->size);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, msg);
    }

    ESP_LOGI(TAG, "install %u bytes into %s @0x%lx", (unsigned)total,
             tgt->label, (unsigned long)tgt->address);

    size_t erase = (total + 4095) & ~(size_t)4095;
    esp_err_t err = esp_partition_erase_range(tgt, 0, erase);
    if (err != ESP_OK) {
        snprintf(msg, sizeof(msg), "{\"ok\":false,\"err\":\"erase %d\"}", (int)err);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, msg);
    }

    size_t got = 0;
    while (got < total) {
        size_t want = total - got;
        if (want > sizeof(buf)) want = sizeof(buf);
        int n = httpd_req_recv(req, (char *)buf, want);
        if (n <= 0) {
            snprintf(msg, sizeof(msg),
                     "{\"ok\":false,\"err\":\"recv %d at %u\"}", n, (unsigned)got);
            httpd_resp_set_type(req, "application/json");
            return httpd_resp_sendstr(req, msg);
        }
        err = esp_partition_write(tgt, got, buf, n);
        if (err != ESP_OK) {
            snprintf(msg, sizeof(msg),
                     "{\"ok\":false,\"err\":\"write %d at %u\"}", (int)err, (unsigned)got);
            httpd_resp_set_type(req, "application/json");
            return httpd_resp_sendstr(req, msg);
        }
        got += n;
    }

    err = esp_ota_set_boot_partition(tgt);
    snprintf(msg, sizeof(msg),
             "{\"ok\":%s,\"slot\":\"%s\",\"addr\":\"0x%lx\",\"bytes\":%u,\"boot\":%d}",
             err == ESP_OK ? "true" : "false", tgt->label,
             (unsigned long)tgt->address, (unsigned)got, (int)err);
    httpd_resp_set_type(req, "application/json");
    esp_err_t r = httpd_resp_sendstr(req, msg);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(800));
        esp_restart();
    }
    return r;
}

static void start_http(void)
{
    httpd_handle_t srv = NULL;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.lru_purge_enable = true;
    cfg.max_uri_handlers = 8;
    if (httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "httpd start failed");
        return;
    }
    httpd_uri_t u_root    = { .uri = "/",        .method = HTTP_GET,  .handler = root_get };
    httpd_uri_t u_probe   = { .uri = "/probe",   .method = HTTP_GET,  .handler = probe_get };
    httpd_uri_t u_reboot  = { .uri = "/reboot",  .method = HTTP_GET,  .handler = reboot_get };
    httpd_uri_t u_install = { .uri = "/install", .method = HTTP_POST, .handler = install_post };
    httpd_register_uri_handler(srv, &u_root);
    httpd_register_uri_handler(srv, &u_probe);
    httpd_register_uri_handler(srv, &u_reboot);
    httpd_register_uri_handler(srv, &u_install);
    ESP_LOGI(TAG, "httpd on :80");
}

/* ------------------------- wired LAN ------------------------- */
static void net_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
    s_netif = esp_netif_new(&cfg);

    esp_netif_dhcpc_stop(s_netif);
    esp_netif_ip_info_t ip = { 0 };
    IP4_ADDR(&ip.ip, 192, 168, 0, 191);
    IP4_ADDR(&ip.gw, 192, 168, 0, 1);
    IP4_ADDR(&ip.netmask, 255, 255, 255, 0);
    esp_netif_set_ip_info(s_netif, &ip);

    ESP_ERROR_CHECK(hub_w5500_install(&s_eth));
    esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(s_eth);
    ESP_ERROR_CHECK(esp_netif_attach(s_netif, glue));
    ESP_ERROR_CHECK(esp_eth_start(s_eth));
    ESP_LOGI(TAG, "wired LAN started at 192.168.0.191");
}

void app_main(void)
{
    ESP_LOGI(TAG, "t3probe start");
    xTaskCreate(led_task, "led", 2048, NULL, 3, NULL);
    net_start();
    start_http();
}
