// Hub API - Prometheus-compatible read surface for Grafana.
//
// Why Prometheus and not a bespoke format: Grafana ships the Prometheus
// datasource built in, so a customer points Grafana at the hub and it works
// with no plugin, no proxy, no agent. The endpoint paths and JSON envelope below
// are the documented Prometheus HTTP API shapes, which is what makes that work.
//
// Deliberately read-only. Nothing here accepts a write.
//
// Memory: responses are assembled in PSRAM, never internal SRAM, and capped by
// HUB_API_MAX_RESPONSE. Internal RAM is the scarcest resource on this board and
// the API layer must not compete with BACnet or WireGuard for it.

#include "hub_api.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"

static const char *TAG = "hub_api";

#define HUB_API_MAX_RESPONSE (96 * 1024)
#define HUB_API_QBUFSZ        256

static hub_api_point_walk_t   s_point_iter = NULL;
static hub_api_point_get_t    s_point_get  = NULL;
static hub_api_history_iter_t s_history_rd = NULL;
static hub_api_clock_t        s_clock      = NULL;
static httpd_handle_t         s_server     = NULL;
static bool                   s_started    = false;

void hub_api_set_point_source(hub_api_point_walk_t walk)    { s_point_iter = walk; }
void hub_api_set_point_getter(hub_api_point_get_t get)     { s_point_get = get; }
void hub_api_set_history_reader(hub_api_history_iter_t rd) { s_history_rd = rd; }
void hub_api_set_clock(hub_api_clock_t clk)                 { s_clock = clk; }

// One point's history, for local consumers. No buffer, no copy: the provider
// walks the trendlog and calls emit() for each record it finds.
bool hub_api_history_read(const char *point_id, uint32_t t_from, uint32_t t_to,
                          hub_api_point_iter_t emit, void *emit_ctx)
{
    if (s_history_rd == NULL || point_id == NULL || emit == NULL) {
        return false;
    }
    return s_history_rd(NULL, point_id, t_from, t_to, emit, emit_ctx);
}

// Wall clock, Unix seconds. Falls back to uptime only for bench tests; a real
// deployment registers get_current_time() so Grafana plots against real time.
static uint32_t api_now(void)
{
    if (s_clock != NULL) {
        uint32_t t = s_clock();
        if (t > 1600000000u) {
            return t;
        }
    }
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

// ---------------------------------------------------------------- tiny builder

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   overflow;
} sb_t;

static bool sb_init(sb_t *sb, size_t cap)
{
    sb->buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (sb->buf == NULL) {
        sb->buf = malloc(cap);
    }
    if (sb->buf == NULL) {
        return false;
    }
    sb->len = 0;
    sb->cap = cap;
    sb->overflow = false;
    sb->buf[0] = '\0';
    return true;
}

static void sb_free(sb_t *sb)
{
    if (sb->buf != NULL) {
        free(sb->buf);
        sb->buf = NULL;
    }
}

static void sb_putn(sb_t *sb, const char *s, size_t n)
{
    if (sb->overflow) {
        return;
    }
    if (sb->len + n + 1 > sb->cap) {
        sb->overflow = true;
        return;
    }
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
}

static void sb_puts(sb_t *sb, const char *s)
{
    sb_putn(sb, s, strlen(s));
}

static void sb_printf(sb_t *sb, const char *fmt, ...)
{
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t m = ((size_t)n < sizeof(tmp)) ? (size_t)n : sizeof(tmp) - 1;
        sb_putn(sb, tmp, m);
    }
}

static void sb_json_escape(sb_t *sb, const char *s)
{
    for (const char *p = s; p != NULL && *p != '\0'; p++) {
        switch (*p) {
        case '"':  sb_puts(sb, "\\\""); break;
        case '\\': sb_puts(sb, "\\\\"); break;
        case '\n': sb_puts(sb, "\\n");  break;
        case '\r': sb_puts(sb, "\\r");  break;
        case '\t': sb_puts(sb, "\\t");  break;
        default:   sb_putn(sb, p, 1);   break;
        }
    }
}

// -------------------------------------------------------------- name handling

// Prometheus metric names are [a-zA-Z_:][a-zA-Z0-9_:]*. Point identities are
// not, so they travel unchanged in the "point" label and the sanitised form
// exists only as the metric name.
static void metric_name(char *dst, size_t dst_len, const char *src)
{
    if (dst_len < 4 || src == NULL) {
        if (dst_len > 0) {
            dst[0] = '\0';
        }
        return;
    }
    size_t i = 0;
    dst[i++] = 't';
    dst[i++] = '3';
    dst[i++] = '_';
    for (const char *p = src; *p != '\0' && i + 1 < dst_len; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            dst[i++] = c;
        } else {
            dst[i++] = '_';
        }
    }
    dst[i] = '\0';
}

static bool name_matches(const char *query, const hub_api_point_t *pt, const char *sanitised)
{
    if (query == NULL || query[0] == '\0' || strcmp(query, "*") == 0) {
        return true;
    }
    if (strcmp(query, sanitised) == 0) {
        return true;
    }
    if (pt->point_id != NULL && strcmp(query, pt->point_id) == 0) {
        return true;
    }
    const char *eq = strchr(query, '=');
    if (eq != NULL) {
        const char *val = eq + 1;
        while (*val == ' ' || *val == '"' || *val == '\'') {
            val++;
        }
        size_t n = strcspn(val, "\"}");
        char want[96];
        if (n < sizeof(want)) {
            memcpy(want, val, n);
            want[n] = '\0';
            if (strcmp(want, sanitised) == 0 ||
                (pt->point_id != NULL && strcmp(want, pt->point_id) == 0)) {
                return true;
            }
        }
    }
    return false;
}

static void format_value(char *out, size_t n, const hub_api_point_t *pt)
{
    if (!pt->valid) {
        snprintf(out, n, "NaN");
    } else {
        snprintf(out, n, "%.4f", (double)pt->value);
    }
}

// ------------------------------------------------------------------- /metrics

typedef struct {
    sb_t *sb;
} metrics_ctx_t;

static bool metrics_emit(void *ctx, const hub_api_point_t *pt)
{
    metrics_ctx_t *m = (metrics_ctx_t *)ctx;
    char name[64];
    char val[32];
    metric_name(name, sizeof(name), pt->point_id);
    format_value(val, sizeof(val), pt);

    sb_puts(m->sb, name);
    sb_puts(m->sb, "{point=\"");
    sb_json_escape(m->sb, pt->point_id != NULL ? pt->point_id : "");
    sb_puts(m->sb, "\"");
    if (pt->unit != NULL && pt->unit[0] != '\0') {
        sb_puts(m->sb, ",unit=\"");
        sb_json_escape(m->sb, pt->unit);
        sb_puts(m->sb, "\"");
    }
    sb_puts(m->sb, "} ");
    sb_puts(m->sb, val);
    sb_puts(m->sb, "\n");
    return true;
}

// The whole surface is anonymous and read-only, so a page on another origin may
// read it. GET without custom headers is a simple request, so this one header is
// all a browser needs; there is no preflight and no OPTIONS handler to add.
static void add_cors(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
}

static esp_err_t h_metrics(httpd_req_t *req)
{
    add_cors(req);
    if (s_point_iter == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no point source");
    }
    sb_t sb;
    if (!sb_init(&sb, HUB_API_MAX_RESPONSE)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    metrics_ctx_t ctx = { .sb = &sb };
    s_point_iter(&ctx, metrics_emit);

    httpd_resp_set_type(req, "text/plain; version=0.0.4; charset=utf-8");
    esp_err_t err = httpd_resp_send(req, sb.buf, sb.len);
    sb_free(&sb);
    return err;
}

// -------------------------------------------------- /api/v1/series and labels

typedef struct {
    sb_t *sb;
    bool  first;
} series_ctx_t;

static bool series_emit(void *ctx, const hub_api_point_t *pt)
{
    series_ctx_t *c = (series_ctx_t *)ctx;
    char name[64];
    metric_name(name, sizeof(name), pt->point_id);

    if (!c->first) {
        sb_puts(c->sb, ",");
    }
    c->first = false;

    sb_puts(c->sb, "{\"__name__\":\"");
    sb_puts(c->sb, name);
    sb_puts(c->sb, "\",\"point\":\"");
    sb_json_escape(c->sb, pt->point_id != NULL ? pt->point_id : "");
    sb_puts(c->sb, "\",\"unit\":\"");
    sb_json_escape(c->sb, pt->unit != NULL ? pt->unit : "");
    sb_puts(c->sb, "\"}");
    return true;
}

static esp_err_t h_series(httpd_req_t *req)
{
    add_cors(req);
    if (s_point_iter == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no point source");
    }
    sb_t sb;
    if (!sb_init(&sb, HUB_API_MAX_RESPONSE)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    series_ctx_t ctx = { .sb = &sb, .first = true };
    sb_puts(&sb, "{\"status\":\"success\",\"data\":[");
    s_point_iter(&ctx, series_emit);
    sb_puts(&sb, "]}");

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, sb.buf, sb.len);
    sb_free(&sb);
    return err;
}

static esp_err_t h_labels(httpd_req_t *req)
{
    add_cors(req);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req,
        "{\"status\":\"success\",\"data\":[\"__name__\",\"point\",\"unit\"]}");
}

// ------------------------------------------------------------- /api/v1/points

// Plain JSON view of the point list for anything that is not a Prometheus
// client: the screen editor's point picker, a customer's own page, a quick curl.
// Same walker, same ids, same values as /metrics, so the two can never disagree.
typedef struct {
    sb_t *sb;
    bool  first;
} points_ctx_t;

static bool points_emit(void *ctx, const hub_api_point_t *pt)
{
    points_ctx_t *c = (points_ctx_t *)ctx;
    char val[32];
    format_value(val, sizeof(val), pt);

    if (!c->first) {
        sb_puts(c->sb, ",");
    }
    c->first = false;

    sb_puts(c->sb, "{\"id\":\"");
    sb_json_escape(c->sb, pt->point_id != NULL ? pt->point_id : "");
    sb_puts(c->sb, "\",\"name\":\"");
    sb_json_escape(c->sb, pt->name != NULL ? pt->name : "");
    sb_puts(c->sb, "\",\"unit\":\"");
    sb_json_escape(c->sb, pt->unit != NULL ? pt->unit : "");
    sb_puts(c->sb, "\",\"valid\":");
    sb_puts(c->sb, pt->valid ? "true" : "false");
    sb_puts(c->sb, ",\"ts\":");
    sb_printf(c->sb, "%u", (unsigned)(pt->ts != 0 ? pt->ts : api_now()));
    sb_puts(c->sb, ",\"value\":\"");
    sb_puts(c->sb, val);
    sb_puts(c->sb, "\"}");
    return true;
}

static esp_err_t h_points(httpd_req_t *req)
{
    add_cors(req);
    if (s_point_iter == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no point source");
    }
    sb_t sb;
    if (!sb_init(&sb, HUB_API_MAX_RESPONSE)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    points_ctx_t ctx = { .sb = &sb, .first = true };
    sb_puts(&sb, "{\"status\":\"success\",\"data\":[");
    s_point_iter(&ctx, points_emit);
    sb_puts(&sb, "]}");

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, sb.buf, sb.len);
    sb_free(&sb);
    return err;
}

// -------------------------------------------------------------------- /query

typedef struct {
    sb_t       *sb;
    bool        first;
    const char *query;
    uint32_t    now;
} vector_ctx_t;

static bool vector_emit(void *ctx, const hub_api_point_t *pt)
{
    vector_ctx_t *c = (vector_ctx_t *)ctx;
    char name[64];
    char val[32];
    metric_name(name, sizeof(name), pt->point_id);
    if (!name_matches(c->query, pt, name)) {
        return true;
    }
    format_value(val, sizeof(val), pt);

    if (!c->first) {
        sb_puts(c->sb, ",");
    }
    c->first = false;

    sb_puts(c->sb, "{\"metric\":{\"__name__\":\"");
    sb_puts(c->sb, name);
    sb_puts(c->sb, "\",\"point\":\"");
    sb_json_escape(c->sb, pt->point_id != NULL ? pt->point_id : "");
    sb_puts(c->sb, "\"},\"value\":[");
    sb_printf(c->sb, "%u,\"%s\"]}", (unsigned)c->now, val);
    return true;
}

static esp_err_t h_query(httpd_req_t *req)
{
    add_cors(req);
    char qs[HUB_API_QBUFSZ];
    char q[HUB_API_QBUFSZ] = { 0 };

    if (s_point_iter == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no point source");
    }
    if (httpd_req_get_url_query_str(req, qs, sizeof(qs)) == ESP_OK) {
        httpd_query_key_value(qs, "query", q, sizeof(q));
    }

    sb_t sb;
    if (!sb_init(&sb, 32 * 1024)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    vector_ctx_t ctx = {
        .sb    = &sb,
        .first = true,
        .query = q[0] ? q : NULL,
        .now   = api_now(),
    };
    sb_puts(&sb, "{\"status\":\"success\",\"data\":{\"resultType\":\"vector\",\"result\":[");
    s_point_iter(&ctx, vector_emit);
    sb_puts(&sb, "]}}");

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, sb.buf, sb.len);
    sb_free(&sb);
    return err;
}

// -------------------------------------------------------------- /query_range

// One series per point, with every sample of that point inside it.
//
// The first version emitted a one-sample series per trendlog record. That is
// valid JSON but it is not what Grafana plots: the Prometheus datasource keys a
// series by its labels, so repeated series with the same name collapse into one
// and all but the first sample disappear. Grouping therefore has to happen
// here. The reader stays a stream, and this layer collects, orders and folds.
//
// Cost: one buffer in PSRAM, capped. When the cap is reached the read stops and
// the response says so in "warnings"; Grafana accepts that field.

#define QR_MAX_GROUPS   32
#define QR_MAX_SAMPLES  4096

typedef struct {
    uint32_t ts;
    float    v;
    uint16_t grp;
    bool     valid;
} qr_sample_t;

typedef struct {
    char     id[40];
} qr_group_t;

typedef struct {
    qr_group_t  *groups;
    qr_sample_t *samples;
    uint16_t     n_groups;
    uint16_t     n_samples;
    bool         truncated;
} qr_ctx_t;

static int qr_group_for(qr_ctx_t *c, const char *point_id)
{
    for (uint16_t i = 0; i < c->n_groups; i++) {
        if (strcmp(c->groups[i].id, point_id) == 0) {
            return (int)i;
        }
    }
    if (c->n_groups >= QR_MAX_GROUPS) {
        return -1;
    }
    strncpy(c->groups[c->n_groups].id, point_id, sizeof(c->groups[0].id) - 1);
    c->groups[c->n_groups].id[sizeof(c->groups[0].id) - 1] = '\0';
    return (int)c->n_groups++;
}

static bool qr_collect(void *ctx, const hub_api_point_t *pt)
{
    qr_ctx_t *c = (qr_ctx_t *)ctx;
    if (pt->point_id == NULL) {
        return true;
    }
    int g = qr_group_for(c, pt->point_id);
    if (g < 0) {
        c->truncated = true;
        return true;   // keep the groups we have, skip the rest
    }
    if (c->n_samples >= QR_MAX_SAMPLES) {
        c->truncated = true;
        return false;  // stop the reader; further records cannot be reported
    }
    qr_sample_t *s = &c->samples[c->n_samples++];
    // Historical sample time comes from the trendlog record itself
    // (Str_mon_element.time). ts == 0 means the reader did not supply one.
    s->ts    = (pt->ts != 0) ? pt->ts : api_now();
    s->v     = pt->value;
    s->valid = pt->valid;
    s->grp   = (uint16_t)g;
    return true;
}

static int qr_cmp(const void *a, const void *b)
{
    const qr_sample_t *x = (const qr_sample_t *)a;
    const qr_sample_t *y = (const qr_sample_t *)b;
    if (x->grp != y->grp) {
        return (int)x->grp - (int)y->grp;
    }
    if (x->ts < y->ts) return -1;
    if (x->ts > y->ts) return 1;
    return 0;
}

static void qr_emit(sb_t *sb, const qr_ctx_t *c)
{
    sb_puts(sb, "{\"status\":\"success\",\"data\":{\"resultType\":\"matrix\",\"result\":[");
    uint16_t i = 0;
    bool first_series = true;
    while (i < c->n_samples) {
        uint16_t g = c->samples[i].grp;
        char name[64];
        metric_name(name, sizeof(name), c->groups[g].id);

        if (!first_series) {
            sb_puts(sb, ",");
        }
        first_series = false;

        sb_puts(sb, "{\"metric\":{\"__name__\":\"");
        sb_puts(sb, name);
        sb_puts(sb, "\",\"point\":\"");
        sb_json_escape(sb, c->groups[g].id);
        sb_puts(sb, "\"},\"values\":[");

        bool first_value = true;
        while (i < c->n_samples && c->samples[i].grp == g) {
            const qr_sample_t *s = &c->samples[i++];
            if (!first_value) {
                sb_puts(sb, ",");
            }
            first_value = false;
            if (s->valid) {
                sb_printf(sb, "[%u,\"%.4f\"]", (unsigned)s->ts, (double)s->v);
            } else {
                sb_printf(sb, "[%u,\"NaN\"]", (unsigned)s->ts);
            }
        }
        sb_puts(sb, "]}");
    }
    sb_puts(sb, "]}}");
}

static esp_err_t h_query_range(httpd_req_t *req)
{
    add_cors(req);
    char qs[HUB_API_QBUFSZ];
    char q[HUB_API_QBUFSZ] = { 0 };
    char st[24] = { 0 }, en[24] = { 0 }, step[24] = { 0 };

    if (s_history_rd == NULL) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req,
            "{\"status\":\"error\",\"errorType\":\"unavailable\","
            "\"error\":\"history reader not registered\"}");
    }
    if (httpd_req_get_url_query_str(req, qs, sizeof(qs)) == ESP_OK) {
        httpd_query_key_value(qs, "query", q, sizeof(q));
        httpd_query_key_value(qs, "start", st, sizeof(st));
        httpd_query_key_value(qs, "end",   en, sizeof(en));
        httpd_query_key_value(qs, "step",  step, sizeof(step));
    }
    (void)step;

    sb_t sb;
    if (!sb_init(&sb, HUB_API_MAX_RESPONSE)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    qr_ctx_t ctx = { 0 };
    ctx.groups  = heap_caps_calloc(QR_MAX_GROUPS, sizeof(qr_group_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ctx.groups == NULL) {
        ctx.groups = calloc(QR_MAX_GROUPS, sizeof(qr_group_t));
    }
    ctx.samples = heap_caps_malloc(QR_MAX_SAMPLES * sizeof(qr_sample_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ctx.samples == NULL) {
        ctx.samples = malloc(QR_MAX_SAMPLES * sizeof(qr_sample_t));
    }
    if (ctx.groups == NULL || ctx.samples == NULL) {
        free(ctx.groups);
        free(ctx.samples);
        sb_free(&sb);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }

    uint32_t t_from = st[0] ? (uint32_t)strtoul(st, NULL, 10) : 0;
    uint32_t t_to   = en[0] ? (uint32_t)strtoul(en, NULL, 10) : 0;

    s_history_rd(&ctx, q[0] ? q : NULL, t_from, t_to, qr_collect, &ctx);
    if (ctx.n_samples > 1) {
        qsort(ctx.samples, ctx.n_samples, sizeof(qr_sample_t), qr_cmp);
    }
    qr_emit(&sb, &ctx);
    if (ctx.truncated && !sb.overflow) {
        // Prometheus permits warnings next to data. A consumer that ignores the
        // field still plots what fit.
        sb.len -= 2;  // reopen the data object: drop the closing "}}"
        sb.buf[sb.len] = '\0';
        sb_puts(&sb, "},\"warnings\":[\"response truncated at ");
        sb_printf(&sb, "%u samples\"]}", (unsigned)QR_MAX_SAMPLES);
    }

    free(ctx.groups);
    free(ctx.samples);

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, sb.buf, sb.len);
    sb_free(&sb);
    return err;
}

// --------------------------------------------------------------- registration

static esp_err_t register_all(httpd_handle_t server)
{
    const httpd_uri_t uris[] = {
        { .uri = "/metrics",            .method = HTTP_GET, .handler = h_metrics },
        { .uri = "/api/v1/query",       .method = HTTP_GET, .handler = h_query },
        { .uri = "/api/v1/query_range", .method = HTTP_GET, .handler = h_query_range },
        { .uri = "/api/v1/labels",      .method = HTTP_GET, .handler = h_labels },
        { .uri = "/api/v1/series",      .method = HTTP_GET, .handler = h_series },
        { .uri = "/api/v1/points",      .method = HTTP_GET, .handler = h_points },
    };
    esp_err_t err = ESP_OK;
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        esp_err_t r = httpd_register_uri_handler(server, &uris[i]);
        if (r != ESP_OK && r != ESP_ERR_HTTPD_HANDLER_EXISTS) {
            ESP_LOGE(TAG, "register %s failed: %s", uris[i].uri, esp_err_to_name(r));
            err = r;
        }
    }
    return err;
}

esp_err_t hub_api_attach(void *existing_server_handle)
{
    if (existing_server_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_server = (httpd_handle_t)existing_server_handle;
    esp_err_t err = register_all(s_server);
    if (err == ESP_OK) {
        s_started = true;
        ESP_LOGI(TAG, "hub api attached to the web server on :80 (/metrics, /api/v1/*)");
    }
    return err;
}

esp_err_t hub_api_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    // This firmware has one HTTP server and wifi_web_server.c owns it on port 80.
    // Starting a second one used to produce a split surface: whichever caller ran
    // first won port 80 and the other one either moved to 8080 or failed, so the
    // config page and /metrics were never on the same origin. Stay deferred and
    // let the web server hand us its handle through hub_api_attach() once its own
    // handlers are registered.
    ESP_LOGI(TAG, "hub api deferred until the web server attaches it");
    return ESP_ERR_INVALID_STATE;
}
