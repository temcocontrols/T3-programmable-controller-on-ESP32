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
    // Sample time, Unix seconds. Historical samples must fill this from the
    // trendlog record (Str_mon_element.time, big endian on flash). Live samples
    // may leave it 0, which means "now" and is filled in by the API layer.
    uint32_t ts;
} hub_api_point_t;

// Provider contract. The firmware implements this once, against the point tables.
// Return false to stop the walk early (e.g. buffer full).
typedef bool (*hub_api_point_iter_t)(void *ctx, const hub_api_point_t *pt);

// Walk every live point, calling emit(emit_ctx, &point) for each one. The walker
// owns the traversal, the API layer owns the response. Return false to stop.
typedef bool (*hub_api_point_walk_t)(void *emit_ctx, hub_api_point_iter_t emit);

// The point source. Must be registered before hub_api_start().
// Deliberately a callback rather than a direct dependency, so the API layer stays
// free of point-table knowledge and can be unit tested with a stub.
void hub_api_set_point_source(hub_api_point_walk_t walk);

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

// Read one point's history for a local consumer that is not an HTTP handler.
// Currently the only caller is the JSON screen chart (ui_json_live.c), which
// draws a trend line on the panel. It goes through the same reader that feeds
// /api/v1/query_range, so the panel and Grafana cannot disagree about samples.
// Returns false when no reader is registered or the point is unknown.
bool hub_api_history_read(const char *point_id, uint32_t t_from, uint32_t t_to,
                          hub_api_point_iter_t emit, void *emit_ctx);

// Wall clock, Unix seconds. Prometheus timestamps must be wall clock, not uptime,
// or Grafana draws every sample at 1970. The firmware already owns a clock
// (get_current_time(), RTC + SNTP), so this hook keeps the API layer free of it.
// Optional: without it the layer falls back to esp_timer uptime, which is only
// good enough for a bench test.
typedef uint32_t (*hub_api_clock_t)(void);
void hub_api_set_clock(hub_api_clock_t clk);

// Register the provider callbacks and bring the API up.
// This layer owns no server. It returns ESP_ERR_INVALID_STATE while no server
// has been handed to it, which is the normal case at boot: wifi_web_server.c
// owns port 80 and calls hub_api_attach() with its handle once its own handlers
// are registered. ESP_ERR_INVALID_STATE therefore means "deferred", not "failed".
esp_err_t hub_api_start(void);

// Register handlers on an existing httpd handle. This is the only way the API
// becomes reachable, so the whole surface answers on the same origin and port as
// the rest of the web UI. Safe to call once; repeated calls re-register and the
// duplicate URI error is ignored.
esp_err_t hub_api_attach(void *existing_server_handle);

#ifdef __cplusplus
}
#endif
