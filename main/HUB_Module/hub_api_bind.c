// hub_api_bind.c - binds the read-only hub API to this firmware's own data.
//
// This is the only file that knows about point tables and the trendlog partition.
// hub_api_prom.c stays generic; everything below is T3000 specifics.
//
// Point identity is the native T3000 form the customer already sees on the panel:
// AI1/AI2 analog inputs, BI1 digital inputs, AO/BO outputs, AV/BV variables.
// Numbering is within type, and counters advance for every slot whether or not it
// is named, so ids stay stable when a point in the middle is blank.
//
// Two details here can only be confirmed against a live panel, both flagged
// UNVERIFIED below. Neither changes the shape of the API, only the labels.

#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

#include "ud_str.h"
#include "user_data.h"
#include "flash.h"
#include "HUB_Module/hub_api.h"

static const char *TAG = "hub_bind";

// flash.c owns these; declared here with its signature (uint16_t page).
extern esp_err_t read_trendlog(uint16_t page_total, uint8_t seg);
extern esp_err_t read_trendlog_bytes(uint16_t page_total, uint8_t seg,
                                     void *dst, size_t dst_len);
extern uint16_t trendlog_pages_for_range(uint32_t t_from, uint32_t t_to,
                                         uint16_t *out, uint16_t out_max);

#define BIND_TREND_MAX_PAGES  4096   // 16 MB ring; the legacy window reports 16
#define BIND_ELEMS_PER_SEG    25   // 400 bytes / 16-byte Str_mon_element
#define BIND_ELEMS_LAST_SEG    6   // 96 bytes / 16
#define BIND_SEGS_PER_PAGE    11   // 10 full segments plus the tail

// Values on the wire are int32 scaled by 1000, same as the trendlog writer.
#define BIND_SCALE 1000.0f

// Table codes carried in Point_Net.point_type. ud_str.h defines the equate
// OUT=0, IN=1, VAR=2 and the protocol layer uses the +1 form, so both spellings
// are accepted. UNVERIFIED: which one the trendlog actually stores is a one-curl
// check on the bench (compare /query AI1 against query_range for AI1).
static bool type_is_input(uint8_t t)  { return t == IN || t == IN + 1; }
static bool type_is_output(uint8_t t) { return t == OUT || t == OUT + 1; }
static bool type_is_var(uint8_t t)    { return t == VAR || t == VAR + 1; }

// ------------------------------------------------------------------ id parsing

typedef enum { KIND_NONE = 0, KIND_AI, KIND_BI, KIND_AO, KIND_BO, KIND_AV, KIND_BV } kind_t;

static const char *kind_label(kind_t k)
{
    switch (k) {
        case KIND_AI: return "AI";
        case KIND_BI: return "BI";
        case KIND_AO: return "AO";
        case KIND_BO: return "BO";
        case KIND_AV: return "AV";
        case KIND_BV: return "BV";
        default:      return "";
    }
}

static bool kind_is_analog(kind_t k)
{
    return k == KIND_AI || k == KIND_AO || k == KIND_AV;
}

// "AI12" -> KIND_AI, 11. Returns KIND_NONE when the text is not a point id.
static kind_t parse_id(const char *id, int *number)
{
    if (id == NULL || id[0] == '\0' || id[1] == '\0' || id[2] == '\0') {
        return KIND_NONE;
    }
    if (!isalpha((unsigned char)id[0]) || !isalpha((unsigned char)id[1])) {
        return KIND_NONE;
    }
    const char *p = id + 2;
    if (!isdigit((unsigned char)*p)) {
        return KIND_NONE;
    }
    int v = 0;
    while (isdigit((unsigned char)*p)) {
        v = v * 10 + (*p - '0');
        p++;
    }
    if (*p != '\0' || v <= 0) {
        return KIND_NONE;
    }

    char a = (char)toupper((unsigned char)id[0]);
    char b = (char)toupper((unsigned char)id[1]);
    kind_t k = KIND_NONE;
    if (a == 'A' && b == 'I') k = KIND_AI;
    else if (a == 'B' && b == 'I') k = KIND_BI;
    else if (a == 'A' && b == 'O') k = KIND_AO;
    else if (a == 'B' && b == 'O') k = KIND_BO;
    else if (a == 'A' && b == 'V') k = KIND_AV;
    else if (a == 'B' && b == 'V') k = KIND_BV;

    *number = v - 1;
    return k;
}

// ------------------------------------------------------------------ live points

typedef struct {
    hub_api_point_iter_t emit;
    void                *ctx;
} walk_t;

static bool emit_one(walk_t *w, char *id, size_t n, int number, kind_t kind,
                     float value, bool valid)
{
    snprintf(id, n, "%s%d", kind_label(kind), number + 1);
    hub_api_point_t pt;
    memset(&pt, 0, sizeof(pt));
    pt.name     = id;      // sanitised by the API layer into t3_<lowercase>
    pt.point_id = id;
    pt.unit     = NULL;
    pt.value    = value;
    pt.valid    = valid;
    pt.ts       = 0;       // live sample, the layer stamps wall clock
    return w->emit(w->ctx, &pt);
}

static bool walk_points(void *emit_ctx, hub_api_point_iter_t emit)
{
    walk_t w = { .emit = emit, .ctx = emit_ctx };
    char id[12];

    int ai = 0, bi = 0;
    for (int i = 0; i < max_inputs && i < MAX_INS; i++) {
        Str_in_point *p = &inputs[i];
        int number = p->digital_analog ? ai++ : bi++;
        if (p->description[0] == 0) {
            continue;      // empty slot: number consumed, nothing to publish
        }
        if (!emit_one(&w, id, sizeof(id), number,
                      p->digital_analog ? KIND_AI : KIND_BI,
                      (float)p->value / BIND_SCALE, true)) {
            return false;
        }
    }

    int ao = 0, bo = 0;
    for (int i = 0; i < max_outputs && i < MAX_OUTS; i++) {
        Str_out_point *p = &outputs[i];
        int number = p->digital_analog ? ao++ : bo++;
        if (p->description[0] == 0) {
            continue;
        }
        if (!emit_one(&w, id, sizeof(id), number,
                      p->digital_analog ? KIND_AO : KIND_BO,
                      (float)p->value / BIND_SCALE, true)) {
            return false;
        }
    }

    int av = 0, bv = 0;
    for (int i = 0; i < max_vars && i < MAX_VARS; i++) {
        Str_variable_point *p = &vars[i];
        int number = p->digital_analog ? av++ : bv++;
        if (p->description[0] == 0) {
            continue;
        }
        if (!emit_one(&w, id, sizeof(id), number,
                      p->digital_analog ? KIND_AV : KIND_BV,
                      (float)p->value / BIND_SCALE, true)) {
            return false;
        }
    }

    return true;
}

// ------------------------------------------------------------------- one point

static bool get_point(const char *point_id, hub_api_point_t *out)
{
    int number = 0;
    kind_t kind = parse_id(point_id, &number);
    if (kind == KIND_NONE) {
        return false;
    }

    float value = 0.0f;
    bool found = false;

    if (kind == KIND_AI || kind == KIND_BI) {
        int ai = 0, bi = 0;
        for (int i = 0; i < max_inputs && i < MAX_INS && !found; i++) {
            Str_in_point *p = &inputs[i];
            int idx = p->digital_analog ? ai++ : bi++;
            bool analog = (kind == KIND_AI);
            if (idx == number && p->digital_analog == (analog ? 1 : 0) && p->description[0] != 0) {
                value = (float)p->value / BIND_SCALE;
                found = true;
            }
        }
    } else if (kind == KIND_AO || kind == KIND_BO) {
        int ao = 0, bo = 0;
        bool analog = (kind == KIND_AO);
        for (int i = 0; i < max_outputs && i < MAX_OUTS && !found; i++) {
            Str_out_point *p = &outputs[i];
            int idx = p->digital_analog ? ao++ : bo++;
            if (idx == number && p->digital_analog == (analog ? 1 : 0) && p->description[0] != 0) {
                value = (float)p->value / BIND_SCALE;
                found = true;
            }
        }
    } else {
        int av = 0, bv = 0;
        bool analog = (kind == KIND_AV);
        for (int i = 0; i < max_vars && i < MAX_VARS && !found; i++) {
            Str_variable_point *p = &vars[i];
            int idx = p->digital_analog ? av++ : bv++;
            if (idx == number && p->digital_analog == (analog ? 1 : 0) && p->description[0] != 0) {
                value = (float)p->value / BIND_SCALE;
                found = true;
            }
        }
    }

    if (!found) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->name     = point_id;
    out->point_id = point_id;
    out->unit     = NULL;
    out->value    = value;
    out->valid    = true;
    out->ts       = 0;
    return true;
}

// ---------------------------------------------------------------------- history

// The writer stores the time byte-swapped, so it reads back big endian.
static uint32_t read_be_time(uint32_t stored)
{
    return ((stored & 0x000000FFu) << 24) |
           ((stored & 0x0000FF00u) << 8)  |
           ((stored & 0x00FF0000u) >> 8)  |
           ((stored & 0xFF000000u) >> 24);
}

static bool type_matches(kind_t kind, uint8_t t)
{
    switch (kind) {
        case KIND_AI: case KIND_BI: return type_is_input(t);
        case KIND_AO: case KIND_BO: return type_is_output(t);
        case KIND_AV: case KIND_BV: return type_is_var(t);
        default:                    return false;
    }
}

/* The trendlog reader keeps one page in a shared buffer and the page list is
 * reused between calls, so two consumers must not read at the same time. There
 * are two today: the HTTP query_range handler and the panel chart. */
static SemaphoreHandle_t s_hist_lock;

static bool history_range(void *ctx, const char *point_id,
                          uint32_t t_from, uint32_t t_to,
                          hub_api_point_iter_t emit, void *emit_ctx)
{
    (void)ctx;
    if (point_id == NULL) {
        return false;
    }
    int want_number = 0;
    kind_t want = parse_id(point_id, &want_number);
    if (want == KIND_NONE) {
        return false;
    }

    if (s_hist_lock == NULL) {
        s_hist_lock = xSemaphoreCreateMutex();
    }
    if (s_hist_lock != NULL && xSemaphoreTake(s_hist_lock, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return false;   // another reader is busy for too long; report no data
    }

    /* Only the pages that can hold the window are read. The store is a ring, so
     * this is what keeps a four megabyte trendlog as cheap to query as the old
     * sixty-four kilobyte one: a one hour window is a handful of pages, not a
     * walk of the whole ring. */
    static uint16_t *pages = NULL;   // 8 KB, taken once, PSRAM preferred
    if (pages == NULL) {
        pages = (uint16_t *)heap_caps_malloc(BIND_TREND_MAX_PAGES * sizeof(uint16_t),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (pages == NULL) {
            pages = (uint16_t *)malloc(BIND_TREND_MAX_PAGES * sizeof(uint16_t));
        }
        if (pages == NULL) {
            if (s_hist_lock != NULL) xSemaphoreGive(s_hist_lock);
            return false;
        }
    }
    uint16_t page_count = trendlog_pages_for_range(t_from, t_to, pages, BIND_TREND_MAX_PAGES);

    for (uint16_t pi = 0; pi < page_count; pi++) {
        for (int seg = 0; seg < BIND_SEGS_PER_PAGE; seg++) {
            Str_mon_element seg_buf[BIND_ELEMS_PER_SEG];
            if (read_trendlog_bytes(pages[pi], (uint8_t)seg,
                                    seg_buf, sizeof(seg_buf)) != ESP_OK) {
                continue;
            }
            int elems = (seg == BIND_SEGS_PER_PAGE - 1) ? BIND_ELEMS_LAST_SEG
                                                        : BIND_ELEMS_PER_SEG;
            for (int i = 0; i < elems; i++) {
                const Str_mon_element *e = &seg_buf[i];
                if (e->mark != 0x0a0d) {
                    continue;   // unused slot in the ring
                }
                if (e->point.number != want_number) {
                    continue;
                }
                if (!type_matches(want, e->point.point_type)) {
                    continue;
                }
                uint32_t t = read_be_time(e->time);
                if (t_from != 0 && t < t_from) {
                    continue;
                }
                if (t_to != 0 && t > t_to) {
                    continue;
                }
                hub_api_point_t pt;
                memset(&pt, 0, sizeof(pt));
                pt.name     = point_id;
                pt.point_id = point_id;
                pt.unit     = NULL;
                pt.value    = (float)e->value / BIND_SCALE;
                pt.valid    = true;
                pt.ts       = t;
                if (!emit(emit_ctx, &pt)) {
                    if (s_hist_lock != NULL) xSemaphoreGive(s_hist_lock);
                    return false;
                }
            }
        }
    }
    if (s_hist_lock != NULL) xSemaphoreGive(s_hist_lock);
    return true;
}

// ------------------------------------------------------------------------ entry

// Same walker, exposed for other consumers that need the live point list without
// going through HTTP. The SenML uplink uses this so both surfaces report the same
// points in the same order.
bool hub_api_bind_walk(hub_api_point_iter_t emit, void *ctx)
{
    return walk_points(ctx, emit);
}

// One point by id for local consumers that are not HTTP handlers. The deployed
// JSON screens use this for labels named pt_<id>, so a screen shows exactly the
// value Modbus and BACnet serve, from the same tables, with no second copy.
bool hub_api_bind_get_point(const char *point_id, hub_api_point_t *out)
{
    return get_point(point_id, out);
}

esp_err_t hub_api_bind(void)
{
    hub_api_set_point_source(walk_points);
    hub_api_set_point_getter(get_point);
    hub_api_set_history_reader(history_range);
    hub_api_set_clock((hub_api_clock_t)get_current_time);

    esp_err_t err = hub_api_start();
    if (err == ESP_ERR_INVALID_STATE) {
        // Expected: the API owns no server, so it stays deferred until
        // wifi_web_server.c attaches it on port 80. Registration is done now so
        // the first request after the web server comes up is already answered.
        ESP_LOGI(TAG, "hub api bound to point tables and trendlog, waiting for the web server");
        return ESP_OK;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "hub api failed to start: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "hub api bound to point tables and trendlog");
    return ESP_OK;
}
