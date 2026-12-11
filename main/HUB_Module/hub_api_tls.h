#pragma once

// HTTPS listener for the read-only hub API.
//
// Same handlers as the HTTP listener on :80, registered a second time on a TLS
// handle at :443. One implementation, two ports, so a customer that requires
// TLS keeps the same endpoints and the same payloads.
//
// Read-only, like the HTTP surface. No writes, no commands, no auth yet.

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Start the TLS listener on 443 and register the API handlers on it.
// Returns ESP_ERR_INVALID_STATE if TLS is already up, ESP_FAIL if the server
// cannot start. A failure here never stops the HTTP listener.
esp_err_t hub_api_tls_start(void);

// Close the TLS listener. Handlers registered on it are released with it.
void hub_api_tls_stop(void);

// True while the TLS listener is accepting connections.
bool hub_api_tls_is_running(void);

#ifdef __cplusplus
}
#endif
