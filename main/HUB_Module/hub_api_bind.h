#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Bind the read-only hub API to this firmware's point tables and trendlog, then
// start it. Call once the network is up: port 80 if free, else 8080.
// Safe to call more than once; hub_api_start() ignores repeats.
esp_err_t hub_api_bind(void);

#ifdef __cplusplus
}
#endif
