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

void ui_json_live_clear(void)
{
    s_live_n = 0;
    s_live_last_ms = 0;
}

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

void ui_json_live_service(void)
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
