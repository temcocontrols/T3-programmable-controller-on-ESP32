// HTTPS listener for the read-only hub API.
//
// The CM5 answered on 443 with the site certificate. Our API answered on 80
// only, so a customer whose scanner refuses plain HTTP could not read it at all.
// This starts a second listener with the same handlers, so nothing downstream
// changes: same paths, same JSON, same read-only rule.
//
// The certificate is a development default, embedded in the image and shared by
// every unit. It is enough to encrypt the link and to satisfy a port scan. A
// site that wants its own chain replaces the two PEM files and rebuilds, or
// provisions a per-unit certificate later. This is stated plainly in
// Documents/Plan/TLS_API.md and must not be presented to a customer as a
// managed certificate.

#include "hub_api_tls.h"

#include <string.h>

#include "esp_log.h"
#include "esp_https_server.h"

#include "hub_api.h"

static const char *TAG = "hub_api_tls";

// Embedded by EMBED_TXTFILES in main/CMakeLists.txt. The symbol names come from
// the file names, so they must stay api_cert.pem and api_key.pem.
extern const unsigned char api_cert_pem_start[] asm("_binary_api_cert_pem_start");
extern const unsigned char api_cert_pem_end[]   asm("_binary_api_cert_pem_end");
extern const unsigned char api_key_pem_start[]  asm("_binary_api_key_pem_start");
extern const unsigned char api_key_pem_end[]    asm("_binary_api_key_pem_end");

static httpd_handle_t s_tls_server = NULL;

esp_err_t hub_api_tls_start(void)
{
    if (s_tls_server != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
    cfg.servercert  = api_cert_pem_start;
    cfg.servercert_len = (size_t)(api_cert_pem_end - api_cert_pem_start);
    cfg.prvtkey_pem = api_key_pem_start;
    cfg.prvtkey_len = (size_t)(api_key_pem_end - api_key_pem_start);

    // Keep the HTTP side of the config identical to hub_api_start(), so a path
    // behaves the same on both ports and only the transport differs.
    cfg.httpd.server_port      = 443;
    cfg.httpd.lru_purge_enable = true;
    cfg.httpd.stack_size       = 8192;
    cfg.httpd.max_uri_handlers = 12;
    cfg.httpd.uri_match_fn     = httpd_uri_match_wildcard;

    esp_err_t err = httpd_ssl_start(&s_tls_server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_ssl_start failed: %s", esp_err_to_name(err));
        s_tls_server = NULL;
        return err;
    }

    // Same handler table as the HTTP listener. hub_api_attach() registers them
    // on the handle it is given and is safe to repeat on a different handle.
    err = hub_api_attach(s_tls_server);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "handler registration on :443 failed: %s", esp_err_to_name(err));
        httpd_ssl_stop(s_tls_server);
        s_tls_server = NULL;
        return err;
    }

    ESP_LOGI(TAG, "hub api listening on :443 (https, /metrics, /api/v1/*)");
    return ESP_OK;
}

void hub_api_tls_stop(void)
{
    if (s_tls_server == NULL) {
        return;
    }

    httpd_ssl_stop(s_tls_server);
    s_tls_server = NULL;
}

bool hub_api_tls_is_running(void)
{
    return s_tls_server != NULL;
}
