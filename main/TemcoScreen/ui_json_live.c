/* Live point labels for the deployed JSON screens.
 *
 * Design rule: this file reads points, it never writes them, and it keeps no
 * value of its own.  Every second it asks the hub API for one point by id and
 * puts the result on the label.  The point tables stay the only live state in
 * the firmware, so Modbus, BACnet, the local screens and this binding can never
 * disagree about what a point is worth.
 *
 * The name convention is a label named "pt_<point id>", with the same ids the
 * REST and Prometheus surfaces already publish: AI1, BI2, AO1, BO2, AV3, BV1.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "lvgl.h"
#include "HUB_Module/hub_api.h"
#include "ui_json_live.h"

static const char *TAG = "ui_live";

#define LIVE_PREFIX      "pt_"
#define LIVE_MAX         24     /* labels per built screen that ask for a point */
#define LIVE_PERIOD_MS   1000   /* one refresh a second, the panel is not faster */
#define LIVE_ID_LEN      12     /* "AI12" plus slack */

typedef struct {
    lv_obj_t *obj;
    char      id[LIVE_ID_LEN];
} live_entry_t;

static live_entry_t s_live[LIVE_MAX];
static int          s_live_n;
static uint32_t     s_live_last_ms;

/* Single point lookup from hub_api_bind.c, the same one /api/v1/query uses.
 * Declared here rather than in a header because this file is its only consumer. */
extern bool hub_api_bind_get_point(const char *point_id, hub_api_point_t *out);

/* ui_json_live_clear() is defined at the end of this file: it resets the label
 * table and the chart table, and the chart table is declared further down. */

void ui_json_live_note(const char *name, lv_obj_t *obj)
{
    if (!name || !obj) return;

    const size_t plen = sizeof(LIVE_PREFIX) - 1;
    if (strncmp(name, LIVE_PREFIX, plen) != 0) return;

    const char *id = name + plen;
    if (id[0] == '\0' || strlen(id) >= LIVE_ID_LEN) return;

    for (int i = 0; i < s_live_n; i++) {
        if (strcmp(s_live[i].id, id) == 0) return;   /* same point twice on a screen */
    }
    if (s_live_n >= LIVE_MAX) {
        ESP_LOGW(TAG, "live label table full, %s not bound", name);
        return;
    }

    s_live[s_live_n].obj = obj;
    snprintf(s_live[s_live_n].id, sizeof(s_live[0].id), "%s", id);
    s_live_n++;
    ESP_LOGI(TAG, "%s shows point %s", name, id);
}

/* Whole numbers print without decimals so a digital point reads 0 or 1 and an
 * analog point set to 21.0 reads 21, not 21.00. */
static void format_value(char *out, size_t n, const hub_api_point_t *pt)
{
    const float v = pt->value;
    int32_t whole = (int32_t)v;
    float frac = v - (float)whole;
    if (frac < 0.0f) frac = -frac;

    if (frac < 0.005f) {
        snprintf(out, n, "%ld", (long)whole);
    } else {
        snprintf(out, n, "%.2f", (double)v);
    }

    if (pt->unit && pt->unit[0]) {
        const size_t len = strlen(out);
        if (len + 2 < n) snprintf(out + len, n - len, " %s", pt->unit);
    }
}

static void service_labels(void)
{
    if (s_live_n == 0) return;

    const uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    if (s_live_last_ms != 0 && (now - s_live_last_ms) < LIVE_PERIOD_MS) return;
    s_live_last_ms = now;

    char text[28];
    for (int i = 0; i < s_live_n; i++) {
        hub_api_point_t pt;
        if (hub_api_bind_get_point(s_live[i].id, &pt)) {
            format_value(text, sizeof(text), &pt);
        } else {
            snprintf(text, sizeof(text), "--");
        }

        const char *cur = lv_label_get_text(s_live[i].obj);
        if (!cur || strcmp(cur, text) != 0) {
            lv_label_set_text(s_live[i].obj, text);
        }
    }
}

/* ---------------------------------------------------------------- charts
 *
 * A chart is a window on the trendlog, not a second history. The design says
 * how many points, which range and which window length; every sample comes from
 * the same reader /api/v1/query_range uses, so the panel, Grafana and the
 * T3000 screens agree about what a point did.
 *
 * Cost: the trendlog reader walks the flash pages, so a redraw is not free.
 * Three brakes keep it cheap: 60 s between redraws, no redraw when the chart's
 * screen is not on the panel, and one shared 128-sample buffer for all charts.
 */

#define TREND_PREFIX      "trend_"
#define TREND_MAX         8      /* charts per built screen set */
#define TREND_PERIOD_MS   60000  /* one redraw a minute, a trend is not a scope */
#define TREND_WINDOW_S    3600   /* last hour of stored records */
#define TREND_SAMPLES     128    /* hard cap on samples per redraw */

typedef struct {
    lv_obj_t *obj;
    char      id[LIVE_ID_LEN];
    uint32_t  last_ms;
} trend_entry_t;

typedef struct {
    int32_t  v[TREND_SAMPLES];
    uint32_t ts[TREND_SAMPLES];
    int      n;
} trend_buf_t;

static trend_entry_t s_trend[TREND_MAX];
static int           s_trend_n;

void ui_json_chart_note(const char *name, struct _lv_obj_t *obj)
{
    if (!name || !obj) return;

    const size_t plen = sizeof(TREND_PREFIX) - 1;
    if (strncmp(name, TREND_PREFIX, plen) != 0) return;

    const char *id = name + plen;
    if (id[0] == '\0' || strlen(id) >= LIVE_ID_LEN) return;

    for (int i = 0; i < s_trend_n; i++) {
        if (strcmp(s_trend[i].id, id) == 0) return;   /* same point twice */
    }
    if (s_trend_n >= TREND_MAX) {
        ESP_LOGW(TAG, "chart table full, %s not bound", name);
        return;
    }

    s_trend[s_trend_n].obj = obj;
    snprintf(s_trend[s_trend_n].id, sizeof(s_trend[0].id), "%s", id);
    s_trend[s_trend_n].last_ms = 0;
    s_trend_n++;
    ESP_LOGI(TAG, "%s charts point %s", name, id);
}

static bool trend_sample(void *ctx, const hub_api_point_t *pt)
{
    trend_buf_t *b = (trend_buf_t *)ctx;
    if (!pt || !pt->valid) return true;
    if (b->n >= TREND_SAMPLES) return false;

    const float s = pt->value * (float)UI_JSON_CHART_SCALE;
    b->v[b->n]  = (int32_t)(s < 0.0f ? s - 0.5f : s + 0.5f);
    b->ts[b->n] = pt->ts;
    b->n++;
    return true;
}

/* The trendlog is a ring read page by page, so records arrive in storage order,
 * not time order. A line drawn in storage order zig-zags across a wrap. */
static void trend_sort(trend_buf_t *b)
{
    for (int i = 1; i < b->n; i++) {
        const int32_t  v = b->v[i];
        const uint32_t t = b->ts[i];
        int j = i - 1;
        while (j >= 0 && b->ts[j] > t) {
            b->ts[j + 1] = b->ts[j];
            b->v[j + 1]  = b->v[j];
            j--;
        }
        b->ts[j + 1] = t;
        b->v[j + 1]  = v;
    }
}

static void trend_draw(trend_entry_t *e)
{
    lv_chart_series_t *ser = lv_chart_get_series_next(e->obj, NULL);
    if (ser == NULL) return;

    static trend_buf_t buf;   /* one redraw at a time, so one buffer is enough */
    buf.n = 0;

    const time_t now = time(NULL);
    const uint32_t from = (uint32_t)((now > (time_t)TREND_WINDOW_S) ? now - TREND_WINDOW_S : 0);
    hub_api_history_read(e->id, from, 0, trend_sample, &buf);

    const uint32_t want = lv_chart_get_point_count(e->obj);
    if (buf.n == 0) {
        /* No stored record yet: an empty chart is honest, a flat zero line is not. */
        lv_chart_set_all_values(e->obj, ser, LV_CHART_POINT_NONE);
        lv_chart_refresh(e->obj);
        return;
    }
    trend_sort(&buf);

    /* Newest sample lands on the right edge, so a partly filled window grows
     * from the right instead of stretching time. */
    const int keep = (buf.n > (int)want) ? (int)want : buf.n;
    const int skip = buf.n - keep;
    for (uint32_t i = 0; i < want; i++) {
        const int src = skip + (int)i - ((int)want - keep);
        const int32_t val = (src >= 0 && src < buf.n) ? buf.v[src] : LV_CHART_POINT_NONE;
        lv_chart_set_series_value_by_id(e->obj, ser, i, val);
    }
    lv_chart_refresh(e->obj);
}

static void service_charts(void)
{
    if (s_trend_n == 0) return;

    const uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    for (int i = 0; i < s_trend_n; i++) {
        trend_entry_t *e = &s_trend[i];
        if (e->obj == NULL) continue;
        if (lv_obj_get_screen(e->obj) != lv_screen_active()) continue;
        if (e->last_ms != 0 && (now - e->last_ms) < TREND_PERIOD_MS) continue;
        e->last_ms = now;
        trend_draw(e);
    }
}

void ui_json_live_service(void)
{
    service_labels();
    service_charts();
}

void ui_json_live_clear(void)
{
    s_live_n = 0;
    s_live_last_ms = 0;
    s_trend_n = 0;
}
