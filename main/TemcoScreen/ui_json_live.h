#pragma once

/* Live values on deployed JSON screens, without a second point store.
 *
 * A label whose design name is "pt_<point id>" (for example pt_AI1, pt_AV3,
 * pt_BO2) takes its text from that point every second.  The value comes from
 * the same point tables the Modbus, BACnet and local screens already read,
 * through the hub API's own single point lookup, so the display is one more
 * way to address existing data, not a new source of it.
 *
 * Names that do not start with "pt_" are ignored, so nothing changes for any
 * screen that does not ask for a binding. */

struct _lv_obj_t;

/* Trend charts read in tenths, so a 21.4 kW point is stored as 214 and the
 * line keeps one decimal of resolution. The design range in the JSON (min, max)
 * is multiplied by this before it reaches LVGL. */
#define UI_JSON_CHART_SCALE       10
#define UI_JSON_CHART_MAX_POINTS  128
#define UI_JSON_CHART_DEF_POINTS  60

#ifdef __cplusplus
extern "C" {
#endif

/* Called by the renderer for each label it builds.  Cheap: most names return
 * immediately because they do not carry the prefix. */
void ui_json_live_note(const char *name, struct _lv_obj_t *obj);

/* Called by the renderer for each chart it builds.  The design name is
 * "trend_<point id>" (trend_AI5); the series is filled from that point's
 * existing trendlog records, never from a second history store. */
void ui_json_chart_note(const char *name, struct _lv_obj_t *obj);

/* Called by the renderer when the built screens are deleted, so no entry keeps
 * a pointer to a freed object. */
void ui_json_live_clear(void);

/* Called from the LVGL task once per pass.  Refreshes at most once a second. */
void ui_json_live_service(void);

#ifdef __cplusplus
}
#endif
