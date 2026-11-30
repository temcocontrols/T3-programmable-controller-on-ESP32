#pragma once

// Hub API - read-only HTTP surface for external consumers.
// First consumer: Grafana, via its built-in Prometheus datasource.
// Everything here is read-only by design. No writes, no commands.

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// One sample of one point. Called by the API layer while building a response.
// name      : metric name, already sanitised to [a-zA-Z0-9_] by the API layer
// point_id  : original point identity, sent as label "point" (never sanitised away)
// unit      : optional engineering unit label, may be NULL
typedef struct {
    const char *name;
    const char *point_id;
    const char *unit;
    float value;
    bool  valid;
} hub_api_point_t;

// Provider contract. The firmware implements this once, against the point tables.
// Return false to stop the walk early (e.g. buffer full).
typedef bool (*hub_api_point_iter_t)(void *ctx, const hub_api_point_t *pt);

// The point source. Must be registered before hub_api_start().
// Deliberately a callback rather than a direct dependency, so the API layer stays
// free of point-table knowledge and can be unit tested with a stub.
void hub_api_set_point_source(hub_api_point_iter_t iter);

// Look up a single point by its original identity, for /api/v1/query.
// Returns false when unknown.
typedef bool (*hub_api_point_get_t)(const char *point_id, hub_api_point_t *out);
void hub_api_set_point_getter(hub_api_point_get_t get);

// Historical range reader. Feeds /api/v1/query_range from the trendlog store.
// t_from/t_to are Unix seconds. Emit oldest first. Return false to stop.
typedef bool (*hub_api_history_iter_t)(void *ctx, const char *point_id,
                                       uint32_t t_from, uint32_t t_to,
                                       hub_api_point_iter_t emit, void *emit_ctx);
void hub_api_set_history_reader(hub_api_history_iter_t rd);

// Start the HTTP server (or attach handlers to an already running one).
// Safe to call once; repeated calls return ESP_OK.
esp_err_t hub_api_start(void);

// Register handlers on an existing httpd handle instead of starting our own.
// Use this when wifi_web_server.c already owns port 80.
esp_err_t hub_api_attach(void *existing_server_handle);

#ifdef __cplusplus
}
#endif
