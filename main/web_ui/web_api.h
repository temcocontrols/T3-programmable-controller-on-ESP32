#ifndef WEB_API_H
#define WEB_API_H

#include "esp_err.h"
#include "esp_http_server.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Register all REST API handlers (/api/dashboard, /api/live, /api/alarms,
 *        /api/history, /api/config) on the given HTTP server instance.
 */
esp_err_t web_api_register_handlers(httpd_handle_t server);

#ifdef __cplusplus
}
#endif

#endif // WEB_API_H
