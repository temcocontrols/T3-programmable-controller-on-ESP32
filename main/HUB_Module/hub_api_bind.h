#pragma once

#include "esp_err.h"
#include "hub_api.h"

#ifdef __cplusplus
extern "C" {
#endif

// Bind the read-only hub API to this firmware's point tables and trendlog, then
// start it. Call once the network is up: port 80 if free, else 8080.
// Safe to call more than once; hub_api_start() ignores repeats.
esp_err_t hub_api_bind(void);

// Walk the live point tables through the same provider the HTTP layer uses.
// Returns false if the walk was cut short by the emit callback.
bool hub_api_bind_walk(hub_api_point_iter_t emit, void *ctx);

#ifdef __cplusplus
}
#endif
