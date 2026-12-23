/*
 * Runtime renderer for the deployed screen JSON (Level 1: visual MVP).
 *
 * Screens are read from the active slot of the "screen_data" SPIFFS partition
 * and turned into LVGL objects. Supported today:
 *   - one shared wallpaper on LVGL's bottom layer (screens are transparent so
 *     MOVE_LEFT/RIGHT slides widgets only; the background does not move)
 *   - panel / container (bg, border, radius, padding, gradients, shadows)
 *   - label (text, font, alignment, colour)
 *   - image / imagebutton (PNG from images/<name>.json, base64)
 *   - buttons, switches, textareas, dropdowns, checkboxes, rollers, arcs and
 *     calendars (visual only, no Modbus binding yet)
 *   - events: screen_change navigation (SCREEN_LOADED / READY delay, CLICKED,
 *     ALL, VALUE_CHANGED, FOCUSED, DEFOCUSED) and flag_modify show/hide of a
 *     widget addressed by design name
 *
 * Everything that is not understood is ignored; if the start screen cannot be
 * built the LCD stays on a loading/error screen until JSON succeeds.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "nvs.h"
#include "cJSON.h"
#include "mbedtls/base64.h"

#include "lvgl.h"
#include "misc/cache/instance/lv_image_cache.h"
#include "misc/cache/instance/lv_image_header_cache.h"
#include "libs/lodepng/lodepng.h"
#include "ui.h"
#include "screen_transaction.h"
#include "screen_deploy_api.h"
#include "ui_json_render.h"
#include "ui_json_bind.h"
#include "ui_json_events.h"

#define TAG "JsonRender"
#define MAX_SCREENS 16
#define MAX_IMAGES 24

typedef struct {
    char name[64];
    lv_obj_t *scr;
} scr_cache_t;

typedef struct {
    char name[64];
    lv_image_dsc_t dsc;
    void *pixels;
} img_cache_t;

typedef struct {
    char name[64];
    int anim;
    int speed;
    int delay;        /* ms before navigating; used when loading a screen triggers it */
} nav_req_t;

/* flag_modify action: show/hide another widget of the same screen */
typedef struct {
    char target[32];
    char mode[8];     /* add | remove | toggle */
    lv_obj_t *scope;  /* only used when the action is deferred from build time */
} flag_req_t;

/* design name -> object, for the widgets that events address by name */
typedef struct {
    char name[32];
    lv_obj_t *obj;
} named_obj_t;

#define MAX_NAMED_OBJS 96
/* 1 = compile the geometry dumper in.  It stays disabled at runtime because a
 * dump blocks the LVGL task for up to a second on the 115200 console; enable it
 * with POST /api/eez-device/ui-debug {"layout":true} while chasing a layout bug. */
#define UI_JSON_DEBUG_LAYOUT 1

#if UI_JSON_DEBUG_LAYOUT
typedef struct {
    char name[24];
    lv_obj_t *obj;
} dbg_rec_t;
#define DBG_MAX 200
static dbg_rec_t s_dbg[DBG_MAX];
static int s_dbg_n;
static char s_dbg_screen[32];
static lv_obj_t *s_dbg_built;
static bool s_dbg_on;

static int dbg_set(int on)
{
    if (on >= 0 && (bool)on != s_dbg_on) {
        s_dbg_on = on != 0;
        ESP_LOGW(TAG, "layout dump %s", s_dbg_on ? "enabled" : "disabled");
    }
    return s_dbg_on ? 1 : 0;
}

static void dbg_add(const char *name, lv_obj_t *o)
{
    if (!s_dbg_on || !name || !o || s_dbg_n >= DBG_MAX) return;
    snprintf(s_dbg[s_dbg_n].name, sizeof(s_dbg[s_dbg_n].name), "%s", name);
    s_dbg[s_dbg_n].obj = o;
    s_dbg_n++;
}

static void dbg_dump_cb(lv_timer_t *t)
{
    lv_obj_t *scr = (lv_obj_t *)lv_timer_get_user_data(t);
    /* s_dbg[]/s_dbg_screen describe the screen that was built *last*; a pending
     * timer of an earlier screen would print that data under the wrong header. */
    if (scr != s_dbg_built || scr != lv_screen_active()) return;
    if (scr && lv_obj_is_valid(scr)) lv_obj_update_layout(scr);
    ESP_LOGI(TAG, "---- %s: layout dump (%d objects) ----", s_dbg_screen, s_dbg_n);
    for (int i = 0; i < s_dbg_n; i++) {
        lv_obj_t *o = s_dbg[i].obj;
        if (!o || !lv_obj_is_valid(o)) continue;
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        const lv_style_selector_t sel = LV_PART_MAIN | LV_STATE_DEFAULT;
        int bw = (int)lv_obj_get_style_border_width(o, sel);
        int bo = (int)lv_obj_get_style_border_opa(o, sel);
        int bg = (int)lv_obj_get_style_bg_opa(o, sel);
        int rad = (int)lv_obj_get_style_radius(o, sel);
        const void *isrc = NULL;
        if (lv_obj_check_type(o, &lv_image_class)) isrc = lv_image_get_src(o);
        ESP_LOGI(TAG, "  %-22s %3d,%-3d %3dx%-3d rel=%d,%d sty=%dx%d al=%d hid=%d foc=%d bg=%3d bw=%d bo=%3d rad=%d flex=%d pad=%d,%d,%d,%d img=%d",
                 s_dbg[i].name, (int)a.x1, (int)a.y1,
                 (int)(a.x2 - a.x1 + 1), (int)(a.y2 - a.y1 + 1),
                 (int)lv_obj_get_x(o), (int)lv_obj_get_y(o),
                 (int)lv_obj_get_style_width(o, sel), (int)lv_obj_get_style_height(o, sel),
                 (int)lv_obj_get_style_align(o, sel),
                 lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) ? 1 : 0,
                 lv_obj_has_state(o, LV_STATE_FOCUSED) ? 1 : 0,
                 bg, bw, bo, rad,
                 (int)lv_obj_get_style_flex_flow(o, sel),
                 (int)lv_obj_get_style_pad_left(o, sel),
                 (int)lv_obj_get_style_pad_top(o, sel),
                 (int)lv_obj_get_style_pad_right(o, sel),
                 (int)lv_obj_get_style_pad_bottom(o, sel),
                 isrc ? 1 : 0);
    }
}

/* watch read-only value fields for focus changes (they must never show a caret) */
#define WATCH_MAX 10
static struct {
    const char *name;
    lv_obj_t *obj;
    bool foc;
} s_watch[WATCH_MAX];
static int s_watch_n;

static void watch_focus(const char *name, lv_obj_t *o)
{
    if (s_watch_n >= WATCH_MAX) return;
    s_watch[s_watch_n].name = name;
    s_watch[s_watch_n].obj = o;
    s_watch[s_watch_n].foc = false;
    s_watch_n++;
}

static void watch_poll(void)
{
    for (int i = 0; i < s_watch_n; i++) {
        lv_obj_t *o = s_watch[i].obj;
        if (!o || !lv_obj_is_valid(o)) continue;
        bool f = lv_obj_has_state(o, LV_STATE_FOCUSED);
        if (f != s_watch[i].foc) {
            s_watch[i].foc = f;
            ESP_LOGW(TAG, "focus %s = %d", s_watch[i].name ? s_watch[i].name : "?", f);
        }
    }
}
#else
static void watch_focus(const char *name, lv_obj_t *o) { (void)name; (void)o; }
static void watch_poll(void) { }
#endif

static scr_cache_t s_screens[MAX_SCREENS];
static int s_screen_count;
static img_cache_t s_images[MAX_IMAGES];
static int s_image_count;
static lv_obj_t *s_wallpaper_img;
static named_obj_t s_named[MAX_NAMED_OBJS];
static int s_named_count;
static bool s_named_overflow;

/* soft keyboards, so clicking a textarea can attach the one on its screen */
#define MAX_KEYBOARDS 8
static lv_obj_t *s_keyboards[MAX_KEYBOARDS];
static int s_keyboard_count;

static void register_keyboard(lv_obj_t *kb)
{
    if (!kb || s_keyboard_count >= MAX_KEYBOARDS) return;
    s_keyboards[s_keyboard_count++] = kb;
}

static lv_obj_t *find_keyboard(lv_obj_t *scope)
{
    lv_obj_t *scr = lv_obj_get_screen(scope);
    for (int i = 0; i < s_keyboard_count; i++) {
        lv_obj_t *kb = s_keyboards[i];
        if (kb && lv_obj_get_screen(kb) == scr) return kb;
    }
    return NULL;
}

static lv_obj_t *find_named(lv_obj_t *scope, const char *name);

/* The exported JSON has no keyboard->textarea link (the compiled screens get it
 * from _ui_keyboard_set_target), so attach the screen's keyboard on click. */
static void textarea_clicked_cb(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_current_target(e);
    lv_obj_t *kb = find_keyboard(ta);
    if (!kb) return;
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_remove_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

/* a ready/cancel key closes the keyboard, as in the compiled screens */
static void keyboard_done_cb(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_current_target(e);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

/* Forwards LVGL events to the compiled ui_event_<Name>() handler of the widget's
 * design name.  The exported JSON only carries declarative actions (show/hide,
 * navigate); everything semantic (save, apply, scan, set mode…) lives in the
 * firmware handlers, so the renderer bridges by name. */
/* LV_EVENT_ALL includes draw, cover-check and size-changed. Those fire while
 * lv_timer_handler is already refreshing. ui_event_TempSetPoint (no code
 * filter) then lv_textarea_set_text, invalidate, redraw, same event,
 * which starved IDLE0. Only user/input codes belong on the compiled handlers. */
static bool bridge_is_user_event(lv_event_code_t code)
{
    switch (code) {
    case LV_EVENT_PRESSED:
    case LV_EVENT_PRESSING:
    case LV_EVENT_RELEASED:
    case LV_EVENT_CLICKED:
    case LV_EVENT_SHORT_CLICKED:
    case LV_EVENT_LONG_PRESSED:
    case LV_EVENT_LONG_PRESSED_REPEAT:
    case LV_EVENT_VALUE_CHANGED:
    case LV_EVENT_FOCUSED:
    case LV_EVENT_DEFOCUSED:
    case LV_EVENT_READY:
    case LV_EVENT_CANCEL:
    case LV_EVENT_GESTURE:
    case LV_EVENT_KEY:
    case LV_EVENT_LEAVE:
        return true;
    default:
        return false;
    }
}

static void bridge_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (!bridge_is_user_event(code)) return;

    ui_json_event_fn fn = (ui_json_event_fn)lv_event_get_user_data(e);
    if (fn) fn(e);
}

/* A few designs build their content from a screen-load handler instead of from
 * the exported widget tree: Parameters creates its table in
 * UpdateParameterTableFunc() (SCREEN_LOAD_START) and parents it to ui_Panel4,
 * which is rebound to the JSON panel, so forwarding the event is all that is
 * needed.  Screens whose load handlers animate *absolute* geometry must stay
 * filtered (see bridge_event_cb), hence the exception list rather than a
 * blanket forward. */
static bool bridge_forwards_load(const char *name)
{
    return name && strcmp(name, "Parameters") == 0;
}

static void bridge_load_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_SCREEN_LOAD_START && code != LV_EVENT_SCREEN_LOADED) {
        bridge_event_cb(e);
        return;
    }
    ui_json_event_fn fn = (ui_json_event_fn)lv_event_get_user_data(e);
    if (fn) fn(e);
}

static void bridge_attach(lv_obj_t *o, const char *name)
{
    ui_json_event_fn fn = ui_json_events_lookup(name);
    if (!fn) return;
    /* Clickable is decided later by apply_json_flags(); event handlers still
     * fire on objects that are already clickable (buttons, outer arc). */
    lv_obj_add_event_cb(o, bridge_forwards_load(name) ? bridge_load_cb : bridge_event_cb,
                        LV_EVENT_ALL, (void *)fn);
}

/* keyboards declared with an explicit target (future JSON schema):
 * "textarea": "PasswordText"  or  "target": "PasswordText" */
typedef struct {
    lv_obj_t *kb;
    lv_obj_t *scope;
    lv_timer_t *timer;
    char target[32];
} kb_target_t;

#define MAX_KB_TARGETS 8
static kb_target_t s_kb_targets[MAX_KB_TARGETS];
static int s_kb_target_count;

static void kb_target_timer_cb(lv_timer_t *t)
{
    kb_target_t *r = lv_timer_get_user_data(t);
    if (!r || !r->kb || !r->scope) return;
    r->timer = NULL;
    lv_obj_t *ta = find_named(r->scope, r->target);
    if (ta && r->kb) lv_keyboard_set_textarea(r->kb, ta);
    else ESP_LOGW(TAG, "keyboard target %s not found", r->target);
}

static void forget_screen_keyboard_refs(lv_obj_t *screen)
{
    int kept = 0;
    for (int i = 0; i < s_keyboard_count; i++) {
        lv_obj_t *kb = s_keyboards[i];
        if (!kb || !lv_obj_is_valid(kb)) continue;
        if (lv_obj_get_screen(kb) == screen) {
            lv_keyboard_set_textarea(kb, NULL);
            continue;
        }
        s_keyboards[kept++] = kb;
    }
    for (int i = kept; i < s_keyboard_count; i++) s_keyboards[i] = NULL;
    s_keyboard_count = kept;

    for (int i = 0; i < s_kb_target_count; i++) {
        kb_target_t *r = &s_kb_targets[i];
        bool remove = !r->scope || !lv_obj_is_valid(r->scope) ||
                      lv_obj_get_screen(r->scope) == screen;
        if (remove) {
            if (r->timer) {
                lv_timer_delete(r->timer);
            }
            memset(r, 0, sizeof(*r));
        }
    }
}

static bool s_active;
static bool s_build_ok = true;
static bool s_boot_done;
/* How the display decides which UI to draw.
 *
 * This firmware is JSON-only: SquareLine screen constructors are not linked.
 * DefaultScreens JSON (revision 0 seed or a later deploy) is always used. */
typedef enum {
    UI_MODE_AUTO = 0,
    UI_MODE_JSON = 1,
    UI_MODE_COMPILED = 2,
} ui_mode_t;

static ui_mode_t s_mode = UI_MODE_AUTO;
/* set by the watchdog: JSON mode was asked for but could not be served */
static bool s_mode_failed;

static void show_compiled_ui(void);

/* true when the deployed JSON should drive the display right now */
static bool json_mode_wanted(void)
{
    if (!screen_txn_is_ready()) return false;
    /* compiled asks for the placeholder screen; auto and json draw the deploy */
    return s_mode != UI_MODE_COMPILED;
}
static volatile bool s_reload;
static volatile bool s_images_stale;
#define DIRTY_MAX 16
static char s_dirty[DIRTY_MAX][64];
static int s_dirty_n;
static char s_goto[64];
static volatile bool s_goto_req;
static char s_current[64];
static uint32_t s_screen_generation;
static char s_building[64];  /* screen name while build_children is running */
static bool s_nav_lock;
static lv_timer_t *s_nav_unlock_tmr;
static char s_nav_qname[64];
static int s_nav_qanim;
static int s_nav_qspeed;
static int s_nav_qdelay;
static bool s_nav_qvalid;
static char s_error[96];
static lv_obj_t *s_wait_scr;
static TickType_t s_last_nav;   /* when the user last navigated (prewarm gate) */
static volatile TickType_t s_service_tick;  /* last time the renderer loop ran */

static void watchdog_cb(void *arg);   /* esp_timer, defined below */

/* SquareLine uses MOVE_LEFT / MOVE_RIGHT at 500 ms (home exits left, next
 * screen enters from the right). Do not remap that to fade/over/top. */
#define JSON_NAV_MAX_MS 500

/* screens still to be built ahead of time (see prewarm_service) */
#define PREWARM_MAX 24
#define PREWARM_IDLE_MS 3000
#define PREWARM_GAP_MS 1500
static char s_prewarm[PREWARM_MAX][64];
static int s_prewarm_count;
static int s_prewarm_at;
static bool s_prewarm_done;
static TickType_t s_prewarm_last;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

/* ---------- small helpers ---------- */

static int jint(const cJSON *o, const char *k, int def)
{
    const cJSON *v = o ? cJSON_GetObjectItem(o, k) : NULL;
    if (v == NULL || !cJSON_IsNumber(v)) return def;
    return v->valueint;
}

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = o ? cJSON_GetObjectItem(o, k) : NULL;
    if (v == NULL || !cJSON_IsString(v)) return NULL;
    return v->valuestring;
}

static bool jbool(const cJSON *o, const char *k)
{
    const cJSON *v = o ? cJSON_GetObjectItem(o, k) : NULL;
    if (v == NULL) return false;
    if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
    if (cJSON_IsNumber(v)) return v->valueint != 0;
    return false;
}

/* Hub rename changes the JSON key. bind / bind_name / expression / id keep
 * the SquareLine name; geometry from DefaultScreens is the fallback. */
static const char *widget_bind_name(const cJSON *w)
{
    if (!w) return NULL;
    const char *b = jstr(w, "bind");
    if (b && b[0]) return b;
    b = jstr(w, "bind_name");
    if (b && b[0]) return b;
    const char *tt = jstr(w, "text_type");
    if (tt && !strcmp(tt, "expression")) {
        b = jstr(w, "expression");
        if (b && b[0]) return b;
    }
    b = jstr(w, "id");
    if (b && b[0] && (ui_json_bind_known(b) || ui_json_events_lookup(b))) return b;
    return w->string;
}

static bool name_has_firmware(const char *n)
{
    return n && n[0] && (ui_json_bind_known(n) || ui_json_events_lookup(n));
}

static const char *resolve_live_name(const cJSON *w, const char *sub)
{
    const char *n = widget_bind_name(w);
    if (name_has_firmware(n)) return n;
    if (w && name_has_firmware(w->string)) return w->string;
    const char *g = ui_json_bind_name_from_geom(
        s_building, sub ? sub : "",
        jint(w, "x_pos", 0), jint(w, "y_pos", 0),
        jint(w, "width", 0), jint(w, "height", 0));
    return g ? g : n;
}

static bool name_is_sch_automan(const char *name)
{
    if (!name || strncmp(name, "SchAutoMan", 10) != 0) return false;
    const char *p = name + 10;
    return *p >= '0' && *p <= '9';
}

static int slot_index_from_name(const char *n)
{
    if (!n || strncmp(n, "Slot", 4) != 0) return -1;
    if (n[4] < '0' || n[4] > '9' || n[5]) return -1;
    return n[4] - '0';
}

static lv_color_t parse_color(const char *s)
{
    if (!s || !s[0]) return lv_color_black();
    if (s[0] == '#') s++;
    return lv_color_hex((uint32_t)strtoul(s, NULL, 16));
}

static lv_align_t parse_align(const char *s)
{
    if (!s) return LV_ALIGN_CENTER;
    if (!strcmp(s, "top_left")) return LV_ALIGN_TOP_LEFT;
    if (!strcmp(s, "top_mid")) return LV_ALIGN_TOP_MID;
    if (!strcmp(s, "top_right")) return LV_ALIGN_TOP_RIGHT;
    if (!strcmp(s, "left_mid")) return LV_ALIGN_LEFT_MID;
    if (!strcmp(s, "right_mid")) return LV_ALIGN_RIGHT_MID;
    if (!strcmp(s, "bottom_left")) return LV_ALIGN_BOTTOM_LEFT;
    if (!strcmp(s, "bottom_mid")) return LV_ALIGN_BOTTOM_MID;
    if (!strcmp(s, "bottom_right")) return LV_ALIGN_BOTTOM_RIGHT;
    return LV_ALIGN_CENTER;
}

static const lv_font_t *font_from_size(int n)
{
    switch (n) {
    case 10: return &lv_font_montserrat_10;
    case 12: return &lv_font_montserrat_12;
    case 14: return &lv_font_montserrat_14;
    case 16: return &lv_font_montserrat_16;
    case 18: return &lv_font_montserrat_18;
    case 20: return &lv_font_montserrat_20;
    case 30: return &lv_font_montserrat_30;
    case 36: return &lv_font_montserrat_36;
    case 40: return &lv_font_montserrat_40;
    default: return NULL;
    }
}

static const lv_font_t *parse_font(const char *s)
{
    if (!s || !s[0]) return NULL;
    if (!strcmp(s, "Arial80") || !strcmp(s, "ui_font_Arial80") || !strcmp(s, "ARIAL80")) {
        return &ui_font_Arial80;
    }
    const char *p = s;
    while (*p && (*p < '0' || *p > '9')) p++;
    if (*p) {
        const lv_font_t *f = font_from_size(atoi(p));
        if (f) return f;
    }
    return NULL;
}

static const lv_font_t *font_from_json(const cJSON *v)
{
    if (!v) return NULL;
    if (cJSON_IsString(v)) return parse_font(v->valuestring);
    if (cJSON_IsNumber(v)) return font_from_size(v->valueint);
    if (cJSON_IsArray(v) && cJSON_GetArraySize(v) > 0) {
        const lv_font_t *f = font_from_json(cJSON_GetArrayItem(v, 0));
        if (f) return f;
        if (cJSON_GetArraySize(v) > 1) return font_from_json(cJSON_GetArrayItem(v, 1));
    }
    return NULL;
}

/* lv_obj_align_to() variant used by "align_to": out_top_left, out_bottom_mid, ... */
static lv_align_t parse_align_out(const char *s)
{
    if (!s) return LV_ALIGN_OUT_RIGHT_MID;
    if (!strcmp(s, "out_top_left")) return LV_ALIGN_OUT_TOP_LEFT;
    if (!strcmp(s, "out_top_mid")) return LV_ALIGN_OUT_TOP_MID;
    if (!strcmp(s, "out_top_right")) return LV_ALIGN_OUT_TOP_RIGHT;
    if (!strcmp(s, "out_bottom_left")) return LV_ALIGN_OUT_BOTTOM_LEFT;
    if (!strcmp(s, "out_bottom_mid")) return LV_ALIGN_OUT_BOTTOM_MID;
    if (!strcmp(s, "out_bottom_right")) return LV_ALIGN_OUT_BOTTOM_RIGHT;
    if (!strcmp(s, "out_left_top")) return LV_ALIGN_OUT_LEFT_TOP;
    if (!strcmp(s, "out_left_mid")) return LV_ALIGN_OUT_LEFT_MID;
    if (!strcmp(s, "out_left_bottom")) return LV_ALIGN_OUT_LEFT_BOTTOM;
    if (!strcmp(s, "out_right_top")) return LV_ALIGN_OUT_RIGHT_TOP;
    if (!strcmp(s, "out_right_bottom")) return LV_ALIGN_OUT_RIGHT_BOTTOM;
    return LV_ALIGN_OUT_RIGHT_MID;
}

static int parse_anim(const char *s)
{
    if (!s) return LV_SCREEN_LOAD_ANIM_NONE;
    if (!strcmp(s, "FADE_IN") || !strcmp(s, "FADE_ON")) return LV_SCREEN_LOAD_ANIM_FADE_IN;
    if (!strcmp(s, "FADE_OUT")) return LV_SCREEN_LOAD_ANIM_FADE_OUT;
    if (!strcmp(s, "MOVE_LEFT")) return LV_SCREEN_LOAD_ANIM_MOVE_LEFT;
    if (!strcmp(s, "MOVE_RIGHT")) return LV_SCREEN_LOAD_ANIM_MOVE_RIGHT;
    if (!strcmp(s, "MOVE_TOP")) return LV_SCREEN_LOAD_ANIM_MOVE_TOP;
    if (!strcmp(s, "MOVE_BOTTOM")) return LV_SCREEN_LOAD_ANIM_MOVE_BOTTOM;
    if (!strcmp(s, "OVER_LEFT")) return LV_SCREEN_LOAD_ANIM_OVER_LEFT;
    if (!strcmp(s, "OVER_RIGHT")) return LV_SCREEN_LOAD_ANIM_OVER_RIGHT;
    if (!strcmp(s, "OVER_TOP")) return LV_SCREEN_LOAD_ANIM_OVER_TOP;
    if (!strcmp(s, "OVER_BOTTOM")) return LV_SCREEN_LOAD_ANIM_OVER_BOTTOM;
    if (!strcmp(s, "OUT_LEFT")) return LV_SCREEN_LOAD_ANIM_OUT_LEFT;
    if (!strcmp(s, "OUT_RIGHT")) return LV_SCREEN_LOAD_ANIM_OUT_RIGHT;
    if (!strcmp(s, "OUT_TOP")) return LV_SCREEN_LOAD_ANIM_OUT_TOP;
    if (!strcmp(s, "OUT_BOTTOM")) return LV_SCREEN_LOAD_ANIM_OUT_BOTTOM;
    return LV_SCREEN_LOAD_ANIM_NONE;
}

static lv_flex_align_t parse_flex_align(const char *s)
{
    if (!s) return LV_FLEX_ALIGN_START;
    if (!strcmp(s, "space_between")) return LV_FLEX_ALIGN_SPACE_BETWEEN;
    if (!strcmp(s, "space_around")) return LV_FLEX_ALIGN_SPACE_AROUND;
    if (!strcmp(s, "space_evenly")) return LV_FLEX_ALIGN_SPACE_EVENLY;
    if (!strcmp(s, "center")) return LV_FLEX_ALIGN_CENTER;
    if (!strcmp(s, "end")) return LV_FLEX_ALIGN_END;
    return LV_FLEX_ALIGN_START;
}

/* EEZ exports the side as a string ("none", "bottom", "full", ...) */
static lv_border_side_t parse_border_side(const cJSON *v)
{
    if (cJSON_IsString(v) && v->valuestring) {
        const char *s = v->valuestring;
        if (!strcmp(s, "none")) return LV_BORDER_SIDE_NONE;
        if (!strcmp(s, "bottom")) return LV_BORDER_SIDE_BOTTOM;
        if (!strcmp(s, "top")) return LV_BORDER_SIDE_TOP;
        if (!strcmp(s, "left")) return LV_BORDER_SIDE_LEFT;
        if (!strcmp(s, "right")) return LV_BORDER_SIDE_RIGHT;
        if (!strcmp(s, "full")) return LV_BORDER_SIDE_FULL;
        return LV_BORDER_SIDE_FULL;
    }
    if (cJSON_IsNumber(v)) {
        return (lv_border_side_t)v->valueint;
    }
    return LV_BORDER_SIDE_FULL;
}

/* ---------- status ---------- */

static void set_active(bool v)
{
    taskENTER_CRITICAL(&s_lock);
    s_active = v;
    taskEXIT_CRITICAL(&s_lock);
}

static void set_build_ok(bool v)
{
    taskENTER_CRITICAL(&s_lock);
    s_build_ok = v;
    taskEXIT_CRITICAL(&s_lock);
}

static void set_error(const char *e)
{
    taskENTER_CRITICAL(&s_lock);
    snprintf(s_error, sizeof(s_error), "%s", e ? e : "");
    taskEXIT_CRITICAL(&s_lock);
}

static void set_current(const char *n)
{
    taskENTER_CRITICAL(&s_lock);
    snprintf(s_current, sizeof(s_current), "%s", n ? n : "");
    s_screen_generation++;
    taskEXIT_CRITICAL(&s_lock);
}

/* ---------- images ---------- */

/* SquareLine assets are RGB565 in flash. Used when the hub has not uploaded
 * a replacement of the same name. "background" is hub-first so a global
 * wallpaper override does not require painting every screen. */
static lv_image_dsc_t *firmware_image(const char *name)
{
    static const struct {
        const char *n;
        const lv_image_dsc_t *d;
    } t[] = {
        { "background", &ui_img_background },
        { "ui_img_background", &ui_img_background },
        { "rightarrow", &ui_img_rightarrow_png },
        { "leftarrow", &ui_img_leftarrow_png },
        { "backsmallarrow", &ui_img_backsmallarrow_png },
        { "wifisym_Disable", &ui_img_wifisym_Disable_png },
        { "wifisym_0", &ui_img_wifisym_0_png },
        { "wifisym_1", &ui_img_wifisym_1_png },
        { "wifisym_2", &ui_img_wifisym_2_png },
        { "wifisym_3", &ui_img_wifisym_3_png },
        { "wifisym_4", &ui_img_wifisym_4_png },
        { "displayhomescreendot", &ui_img_displayhomescreendot_png },
        { "displayscreendotformenuscreen_gray", &ui_img_displayscreendotformenuscreen_gray_png },
        { "fan_auto_new", &ui_img_fan_auto_new_png },
        { "fan_small", &ui_img_fan_small_png },
        { "fan_withtime", &ui_img_fan_withtime_png },
        { "day_30", &ui_img_day_30_png },
        { "power_symbol_30", &ui_img_power_symbol_30_png },
        { "snowflake_30", &ui_img_snowflake_30_png },
        { "input_40", &ui_img_input_40_png },
        { "output_40", &ui_img_output_40_png },
        { "control_panel_40", &ui_img_control_panel_40_png },
        { "calendar_40", &ui_img_calendar_40_png },
    };
    for (unsigned i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        if (!strcmp(name, t[i].n)) return (lv_image_dsc_t *)t[i].d;
    }
    return NULL;
}

static bool is_wallpaper_name(const char *name)
{
    return name && (!strcmp(name, "background") || !strcmp(name, "ui_img_background"));
}

/* Decode hub PNG once to RGB565 in PSRAM. RAW PNG + a 32 KB LVGL cache cannot
 * hold a 480x320 frame, so every draw (and every MOVE strip) ran lodepng. */
static bool load_hub_png(const char *name, img_cache_t *e)
{
    char *buf = NULL;
    size_t len = 0;
    if (screen_txn_read_active("images", name, &buf, &len) != ESP_OK || !buf) {
        return false;
    }

    cJSON *root = cJSON_ParseWithLength(buf, len);
    free(buf);
    if (!root) return false;

    const char *b64 = jstr(root, "png_base64");
    if (!b64) b64 = jstr(root, "data_base64");
    if (!b64) {
        cJSON_Delete(root);
        return false;
    }

    size_t b64len = strlen(b64);
    size_t png_len = 0;
    int rc = mbedtls_base64_decode(NULL, 0, &png_len, (const unsigned char *)b64, b64len);
    if (rc != 0 && rc != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) {
        cJSON_Delete(root);
        return false;
    }

    unsigned char *png = malloc(png_len + 1);
    size_t written = 0;
    if (!png ||
        mbedtls_base64_decode(png, png_len, &written, (const unsigned char *)b64, b64len) != 0) {
        free(png);
        cJSON_Delete(root);
        return false;
    }
    cJSON_Delete(root);

    unsigned w = 0, h = 0;
    /* LVGL's lodepng is patched: decode32 returns an lv_draw_buf_t*, not packed RGBA. */
    lv_draw_buf_t *decoded = NULL;
    unsigned err = lodepng_decode32((unsigned char **)&decoded, &w, &h, png, written);
    free(png);
    if (err || !decoded || !decoded->data || w == 0 || h == 0) {
        if (decoded) lv_draw_buf_destroy(decoded);
        ESP_LOGW(TAG, "image %s: png decode failed (%u)", name, err);
        return false;
    }

    const uint32_t src_stride = decoded->header.stride ? decoded->header.stride : (w * 4U);
    const size_t rgb_bytes = (size_t)w * (size_t)h * sizeof(uint16_t);
    uint16_t *rgb = heap_caps_malloc(rgb_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!rgb) rgb = malloc(rgb_bytes);
    if (!rgb) {
        lv_draw_buf_destroy(decoded);
        ESP_LOGW(TAG, "image %s: no RAM for %ux%u RGB565", name, w, h);
        return false;
    }

    const uint8_t *src_base = decoded->data;
    for (unsigned y = 0; y < h; y++) {
        const uint8_t *row = src_base + (size_t)y * src_stride;
        uint16_t *dst = rgb + (size_t)y * w;
        for (unsigned x = 0; x < w; x++) {
            const uint8_t r = row[x * 4U + 0];
            const uint8_t g = row[x * 4U + 1];
            const uint8_t b = row[x * 4U + 2];
            dst[x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        }
    }
    lv_draw_buf_destroy(decoded);

    memset(e, 0, sizeof(*e));
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->pixels = rgb;
    e->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    e->dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    e->dsc.header.w = (uint32_t)w;
    e->dsc.header.h = (uint32_t)h;
    e->dsc.header.stride = (uint32_t)w * (uint32_t)sizeof(uint16_t);
    e->dsc.data_size = (uint32_t)rgb_bytes;
    e->dsc.data = (const uint8_t *)rgb;
    ESP_LOGI(TAG, "image %s: cached %ux%u RGB565", name, w, h);
    return true;
}

static lv_image_dsc_t *get_image(const char *name)
{
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < s_image_count; i++) {
        if (!strcmp(s_images[i].name, name)) return &s_images[i].dsc;
    }

    /* Wallpaper: hub image named "background" wins over the factory bitmap. */
    if (is_wallpaper_name(name) && s_image_count < MAX_IMAGES) {
        if (load_hub_png(name, &s_images[s_image_count])) {
            s_image_count++;
            return &s_images[s_image_count - 1].dsc;
        }
        if (strcmp(name, "background") != 0 &&
            load_hub_png("background", &s_images[s_image_count])) {
            s_image_count++;
            return &s_images[s_image_count - 1].dsc;
        }
    }

    lv_image_dsc_t *fw = firmware_image(name);
    if (fw) return fw;

    if (s_image_count >= MAX_IMAGES) {
        ESP_LOGW(TAG, "image %s: cache full", name);
        return NULL;
    }
    if (!load_hub_png(name, &s_images[s_image_count])) {
        ESP_LOGW(TAG, "image %s not readable", name);
        return NULL;
    }
    s_image_count++;
    return &s_images[s_image_count - 1].dsc;
}

/* ---------- navigation ---------- */

static lv_obj_t *get_screen(const char *name);
static lv_obj_t *build_screen(const char *name);
static void settle_content(lv_obj_t *scr);
static lv_obj_t *find_named(lv_obj_t *scope, const char *name);

static void navigate(const char *name, int anim, int speed, int delay);

/* Wallpaper lives on the display bottom layer so MOVE_LEFT/RIGHT only slides
 * widgets. Screens stay transparent. */
static void json_screen_no_bg(lv_obj_t *scr)
{
    if (!scr || !lv_obj_is_valid(scr)) return;
    lv_obj_set_style_bg_opa(scr, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_src(scr, NULL, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_opa(scr, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(scr, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(scr, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(scr, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_width(scr, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
}

/* The root bg_image / bg_color cover the shared wallpaper. An empty bg_image
 * with a colour paints that colour; a named bitmap paints that bitmap. */
static void apply_screen_root(lv_obj_t *scr, const cJSON *root)
{
    if (!scr || !root) return;
    const char *image = jstr(root, "bg_image");
    if (!image) image = jstr(root, "bg_img_src");
    const char *color = jstr(root, "bg_color");
    const bool has_image = image && image[0];
    const bool has_color = color && color[0];
    if (!has_image && !has_color) return;
    /* The asset named "background" is the shared wallpaper. Painting it again
     * on the screen would make it slide with the page change. */
    if (has_image && !strcmp(image, "background")) return;

    if (has_color) {
        lv_obj_set_style_bg_color(scr, parse_color(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (has_image) {
        const lv_image_dsc_t *img = get_image(image);
        if (img) {
            lv_obj_set_style_bg_image_src(scr, img, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_image_opa(scr, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    } else {
        lv_obj_set_style_bg_image_src(scr, NULL, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_image_opa(scr, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void json_wallpaper_install(void)
{
    lv_display_t *d = lv_display_get_default();
    if (!d) return;
    lv_obj_t *bot = lv_display_get_layer_bottom(d);
    if (!bot) return;

    const int32_t hor = lv_display_get_horizontal_resolution(d);
    const int32_t ver = lv_display_get_vertical_resolution(d);
    /* remove_style_all() on create leaves SIZE_CONTENT; force the panel size
     * so the wallpaper cannot collapse into a DPI-tall strip at the top. */
    lv_obj_set_size(bot, hor, ver);
    lv_obj_set_pos(bot, 0, 0);
    lv_obj_set_style_pad_all(bot, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(bot, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(bot, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(bot, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(bot, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_src(bot, NULL, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_flag(bot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(bot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(bot, LV_SCROLLBAR_MODE_OFF);

    const lv_image_dsc_t *src = get_image("background");
    if (!src) src = &ui_img_background;

    if (!s_wallpaper_img || !lv_obj_is_valid(s_wallpaper_img) ||
        lv_obj_get_parent(s_wallpaper_img) != bot) {
        s_wallpaper_img = lv_image_create(bot);
        if (!s_wallpaper_img) return;
        lv_obj_remove_flag(s_wallpaper_img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(s_wallpaper_img, LV_OBJ_FLAG_SCROLLABLE);
    }
    lv_image_set_src(s_wallpaper_img, src);
    lv_image_set_inner_align(s_wallpaper_img, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_set_size(s_wallpaper_img, hor, ver);
    lv_obj_set_pos(s_wallpaper_img, 0, 0);
}

static void json_screen_ready(lv_obj_t *scr)
{
    lv_display_t *d = lv_display_get_default();
    if (!scr || !lv_obj_is_valid(scr) || !d) return;
    lv_obj_set_size(scr, lv_display_get_horizontal_resolution(d),
                    lv_display_get_vertical_resolution(d));
    lv_obj_set_style_align(scr, LV_ALIGN_TOP_LEFT, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(scr, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    /* build_screen() already cleared the root and then applied bg_image /
     * bg_color. Clearing again here wiped a custom background as soon as
     * navigate() entered the screen, including after reboot. */
}

static void nav_unlock_timer_cb(lv_timer_t *t)
{
    (void)t;
    s_nav_unlock_tmr = NULL;
    s_nav_lock = false;
    if (s_nav_qvalid) {
        s_nav_qvalid = false;
        navigate(s_nav_qname, s_nav_qanim, s_nav_qspeed, s_nav_qdelay);
    }
}

static void nav_schedule_unlock(uint32_t ms)
{
    if (s_nav_unlock_tmr) {
        lv_timer_delete(s_nav_unlock_tmr);
        s_nav_unlock_tmr = NULL;
    }
    if (ms == 0) {
        nav_unlock_timer_cb(NULL);
        return;
    }
    s_nav_unlock_tmr = lv_timer_create(nav_unlock_timer_cb, ms, NULL);
    if (s_nav_unlock_tmr) lv_timer_set_repeat_count(s_nav_unlock_tmr, 1);
    else nav_unlock_timer_cb(NULL);
}

/* End of MOVE_LEFT/RIGHT: unlock so the next screen can start. */
static void json_intro_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_SCREEN_LOADED) return;
    nav_schedule_unlock(1);
}

static void navigate(const char *name, int anim, int speed, int delay)
{
    if (!name || !name[0]) return;
    if (s_nav_lock) {
        /* LVGL aborts an in-flight load-anim by snapping. Queue instead. */
        snprintf(s_nav_qname, sizeof(s_nav_qname), "%s", name);
        s_nav_qanim = anim;
        s_nav_qspeed = speed;
        s_nav_qdelay = delay;
        s_nav_qvalid = true;
        return;
    }

    lv_obj_t *scr = get_screen(name);
    if (!scr) {
        ESP_LOGW(TAG, "navigate: screen %s unavailable", name);
        set_error("target screen build failed");
        return;
    }
    lv_obj_t *cur = lv_screen_active();
    if (cur == scr) {
        s_nav_qvalid = false;
        return;
    }

    int spd = speed;
    if (anim != LV_SCREEN_LOAD_ANIM_NONE && spd <= 0) spd = JSON_NAV_MAX_MS;
    if (spd > JSON_NAV_MAX_MS) spd = JSON_NAV_MAX_MS;
    if (delay < 0) delay = 0;

    json_screen_ready(scr);
    if (cur) json_screen_ready(cur);

    s_nav_lock = true;
    s_nav_qvalid = false;
    set_current(name);
    /* Same call as compiled _ui_screen_change(), including the JSON/SquareLine
     * start delay (100 ms on home -> menu). */
    lv_screen_load_anim(scr, (lv_screen_load_anim_t)anim, (uint32_t)spd,
                        (uint32_t)delay, false);
    s_last_nav = xTaskGetTickCount();
}

static void nav_timer_cb(lv_timer_t *t)
{
    nav_req_t *r = lv_timer_get_user_data(t);
    if (r) {
        navigate(r->name, r->anim, r->speed, 0);
        free(r);
    }
}

static void nav_clicked_cb(lv_event_t *e)
{
    nav_req_t *r = lv_event_get_user_data(e);
    if (r) navigate(r->name, r->anim, r->speed, r->delay);
}

/* Screen-loading action ("SCREEN_LOADED"): EEZ's delay is the hold time, e.g.
 * the splash screen stays up for 3000 ms before switching to home. */
static void nav_loaded_cb(lv_event_t *e)
{
    nav_req_t *r = lv_event_get_user_data(e);
    if (!r) return;
    if (r->delay > 0) {
        nav_req_t *c = malloc(sizeof(*c));
        if (!c) return;
        *c = *r;
        lv_timer_t *t = lv_timer_create(nav_timer_cb, (uint32_t)r->delay, c);
        if (t) lv_timer_set_repeat_count(t, 1);
        else free(c);
        return;
    }
    navigate(r->name, r->anim, r->speed, 0);
}

static void nav_free_cb(lv_event_t *e)
{
    free(lv_event_get_user_data(e));
}

/* SquareLine twins are no longer compiled, so JSON is the source of flags.
 * inherit_flags() is kept for a compiled original if one ever exists again. */
static void inherit_flags(lv_obj_t *o, const char *name)
{
    lv_obj_t *src = ui_json_bind_original(name);
    if (!src) return;

    static const lv_obj_flag_t flags[] = {
        LV_OBJ_FLAG_CLICKABLE,
        LV_OBJ_FLAG_CLICK_FOCUSABLE,
        LV_OBJ_FLAG_SCROLLABLE,
        LV_OBJ_FLAG_SCROLL_ELASTIC,
        LV_OBJ_FLAG_SCROLL_MOMENTUM,
        LV_OBJ_FLAG_SCROLL_CHAIN,
        LV_OBJ_FLAG_SCROLL_ON_FOCUS,
        LV_OBJ_FLAG_CHECKABLE,
        LV_OBJ_FLAG_PRESS_LOCK,
    };
    for (size_t i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
        if (lv_obj_has_flag(src, flags[i])) lv_obj_add_flag(o, flags[i]);
        else lv_obj_remove_flag(o, flags[i]);
    }
}

static bool json_flag_is_false(const cJSON *w, const char *key)
{
    const cJSON *v = w ? cJSON_GetObjectItem(w, key) : NULL;
    if (cJSON_IsBool(v)) return cJSON_IsFalse(v);
    if (cJSON_IsNumber(v)) return v->valueint == 0;
    return false;
}

static void set_flag_from_json(lv_obj_t *o, const cJSON *w, const char *key, lv_obj_flag_t flag)
{
    const cJSON *v = w ? cJSON_GetObjectItem(w, key) : NULL;
    if (!cJSON_IsBool(v) && !cJSON_IsNumber(v)) return;
    bool on = cJSON_IsBool(v) ? cJSON_IsTrue(v) : (v->valueint != 0);
    if (on) lv_obj_add_flag(o, flag);
    else lv_obj_remove_flag(o, flag);
}

/* Applied last so bind_events / bridge_attach cannot re-enable a flag the
 * design turned off (inner setpoint arc, Target textarea, menu container). */
static void apply_json_flags(lv_obj_t *o, const cJSON *w)
{
    set_flag_from_json(o, w, "clickable", LV_OBJ_FLAG_CLICKABLE);
    set_flag_from_json(o, w, "click_focusable", LV_OBJ_FLAG_CLICK_FOCUSABLE);
    set_flag_from_json(o, w, "gesture_bubble", LV_OBJ_FLAG_GESTURE_BUBBLE);
    set_flag_from_json(o, w, "scrollable", LV_OBJ_FLAG_SCROLLABLE);
    set_flag_from_json(o, w, "scroll_elastic", LV_OBJ_FLAG_SCROLL_ELASTIC);
    set_flag_from_json(o, w, "scroll_momentum", LV_OBJ_FLAG_SCROLL_MOMENTUM);
    set_flag_from_json(o, w, "scroll_chain", LV_OBJ_FLAG_SCROLL_CHAIN);
}

static void hide_textarea_caret(lv_obj_t *o)
{
    const lv_style_selector_t cs = LV_PART_CURSOR | LV_STATE_DEFAULT;
    lv_obj_set_style_opa(o, LV_OPA_TRANSP, cs);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, cs);
    lv_obj_set_style_border_width(o, 0, cs);
    lv_obj_set_style_border_opa(o, LV_OPA_TRANSP, cs);
    lv_obj_set_style_outline_width(o, 0, cs);
    lv_obj_set_style_outline_opa(o, LV_OPA_TRANSP, cs);
    lv_obj_set_style_shadow_width(o, 0, cs);
    lv_obj_clear_state(o, LV_STATE_FOCUSED);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_textarea_set_cursor_click_pos(o, false);
    lv_textarea_set_text_selection(o, false);
    lv_group_t *g = lv_obj_get_group(o);
    if (g) lv_group_remove_obj(o);
}

/* ---------- style ---------- */

static lv_style_selector_t parse_part(const char *p)
{
    if (!strcmp(p, "MAIN")) return LV_PART_MAIN;
    if (!strcmp(p, "SCROLLBAR")) return LV_PART_SCROLLBAR;
    if (!strcmp(p, "INDICATOR")) return LV_PART_INDICATOR;
    if (!strcmp(p, "KNOB")) return LV_PART_KNOB;
    if (!strcmp(p, "ITEMS")) return LV_PART_ITEMS;
    if (!strcmp(p, "SELECTED")) return LV_PART_SELECTED;
    if (!strcmp(p, "CURSOR")) return LV_PART_CURSOR;
    return LV_PART_MAIN;
}

static lv_state_t parse_state(const char *s)
{
    if (!strcmp(s, "PRESSED")) return LV_STATE_PRESSED;
    if (!strcmp(s, "CHECKED")) return LV_STATE_CHECKED;
    if (!strcmp(s, "FOCUSED")) return LV_STATE_FOCUSED;
    if (!strcmp(s, "EDITED")) return LV_STATE_EDITED;
    if (!strcmp(s, "HOVERED")) return LV_STATE_HOVERED;
    if (!strcmp(s, "DISABLED")) return LV_STATE_DISABLED;
    if (!strcmp(s, "SCROLLED")) return LV_STATE_SCROLLED;
    if (!strcmp(s, "USER_1")) return LV_STATE_USER_1;
    if (!strcmp(s, "USER_2")) return LV_STATE_USER_2;
    return LV_STATE_DEFAULT;
}

static void apply_style_props(lv_obj_t *o, const cJSON *def, lv_style_selector_t sel)
{
    const char *c;
    int n;
    /* Screens stay transparent so the bottom-layer wallpaper does not slide.
     * Widget panels still get their own bg_color / bg_image. */
    const bool screen = (o && lv_obj_get_parent(o) == NULL);

    if (!screen) {
        if ((c = jstr(def, "bg_color"))) lv_obj_set_style_bg_color(o, parse_color(c), sel);
        if ((n = jint(def, "bg_opa", -1)) >= 0) lv_obj_set_style_bg_opa(o, (lv_opa_t)n, sel);
        c = jstr(def, "bg_img_src");
        if (!c) c = jstr(def, "bg_image_src");
        if (c) {
            lv_image_dsc_t *img = get_image(c);
            if (img) lv_obj_set_style_bg_image_src(o, img, sel);
        }
        if ((n = jint(def, "bg_image_opa", -1)) >= 0) {
            lv_obj_set_style_bg_image_opa(o, (lv_opa_t)n, sel);
        } else if ((n = jint(def, "bg_img_opa", -1)) >= 0) {
            lv_obj_set_style_bg_image_opa(o, (lv_opa_t)n, sel);
        }
    }
    if ((n = jint(def, "opa", -1)) >= 0) lv_obj_set_style_opa(o, (lv_opa_t)n, sel);
    if ((n = jint(def, "radius", -1)) >= 0) lv_obj_set_style_radius(o, n, sel);
    if ((n = jint(def, "border_width", -1)) >= 0) lv_obj_set_style_border_width(o, n, sel);
    if ((c = jstr(def, "border_color"))) lv_obj_set_style_border_color(o, parse_color(c), sel);
    if ((n = jint(def, "border_opa", -1)) >= 0) lv_obj_set_style_border_opa(o, (lv_opa_t)n, sel);
    const cJSON *bs = cJSON_GetObjectItem(def, "border_side");
    if (bs) lv_obj_set_style_border_side(o, parse_border_side(bs), sel);
    if ((n = jint(def, "pad_all", -1)) >= 0) lv_obj_set_style_pad_all(o, n, sel);
    if ((n = jint(def, "pad_top", -1)) >= 0) lv_obj_set_style_pad_top(o, n, sel);
    if ((n = jint(def, "pad_bottom", -1)) >= 0) lv_obj_set_style_pad_bottom(o, n, sel);
    if ((n = jint(def, "pad_left", -1)) >= 0) lv_obj_set_style_pad_left(o, n, sel);
    if ((n = jint(def, "pad_right", -1)) >= 0) lv_obj_set_style_pad_right(o, n, sel);
    if ((n = jint(def, "pad_row", -1)) >= 0) lv_obj_set_style_pad_row(o, n, sel);
    if ((n = jint(def, "pad_column", -1)) >= 0) lv_obj_set_style_pad_column(o, n, sel);
    if ((c = jstr(def, "text_color"))) lv_obj_set_style_text_color(o, parse_color(c), sel);
    if ((n = jint(def, "text_opa", -1)) >= 0) lv_obj_set_style_text_opa(o, (lv_opa_t)n, sel);
    {
        const cJSON *tf = cJSON_GetObjectItem(def, "text_font");
        if (!tf) tf = cJSON_GetObjectItem(def, "font");
        if (!tf) tf = cJSON_GetObjectItem(def, "text_size");
        if (tf) {
            const lv_font_t *f = font_from_json(tf);
            if (f) lv_obj_set_style_text_font(o, f, sel);
            else ESP_LOGW(TAG, "unknown text_font on widget");
        }
    }
    if ((c = jstr(def, "text_align"))) {
        lv_text_align_t a = LV_TEXT_ALIGN_AUTO;
        if (!strcmp(c, "left")) a = LV_TEXT_ALIGN_LEFT;
        else if (!strcmp(c, "center")) a = LV_TEXT_ALIGN_CENTER;
        else if (!strcmp(c, "right")) a = LV_TEXT_ALIGN_RIGHT;
        lv_obj_set_style_text_align(o, a, sel);
    }
    if ((n = jint(def, "text_letter_space", -1)) >= 0) lv_obj_set_style_text_letter_space(o, n, sel);
    if ((n = jint(def, "text_line_space", -1)) >= 0) lv_obj_set_style_text_line_space(o, n, sel);
    if ((c = jstr(def, "text_decor"))) {
        lv_text_decor_t d = LV_TEXT_DECOR_NONE;
        if (strstr(c, "underline")) d |= LV_TEXT_DECOR_UNDERLINE;
        if (strstr(c, "strikethrough")) d |= LV_TEXT_DECOR_STRIKETHROUGH;
        lv_obj_set_style_text_decor(o, d, sel);
    }

    if ((c = jstr(def, "shadow_color"))) lv_obj_set_style_shadow_color(o, parse_color(c), sel);
    if ((n = jint(def, "shadow_opa", -1)) >= 0) lv_obj_set_style_shadow_opa(o, (lv_opa_t)n, sel);
    if ((n = jint(def, "shadow_width", -1)) >= 0) lv_obj_set_style_shadow_width(o, n, sel);
    if ((n = jint(def, "shadow_spread", -1)) >= 0) lv_obj_set_style_shadow_spread(o, n, sel);
    if ((n = jint(def, "shadow_offset_x", -1)) >= 0) lv_obj_set_style_shadow_offset_x(o, n, sel);
    if ((n = jint(def, "shadow_offset_y", -1)) >= 0) lv_obj_set_style_shadow_offset_y(o, n, sel);

    if ((c = jstr(def, "outline_color"))) lv_obj_set_style_outline_color(o, parse_color(c), sel);
    if ((n = jint(def, "outline_opa", -1)) >= 0) lv_obj_set_style_outline_opa(o, (lv_opa_t)n, sel);
    if ((n = jint(def, "outline_width", -1)) >= 0) lv_obj_set_style_outline_width(o, n, sel);
    if ((n = jint(def, "outline_pad", -1)) >= 0) lv_obj_set_style_outline_pad(o, n, sel);

    if (!screen) {
        if ((c = jstr(def, "bg_grad_color"))) lv_obj_set_style_bg_grad_color(o, parse_color(c), sel);
        if ((c = jstr(def, "bg_grad_dir"))) {
            lv_grad_dir_t d = LV_GRAD_DIR_NONE;
            if (!strcmp(c, "hor")) d = LV_GRAD_DIR_HOR;
            else if (!strcmp(c, "ver")) d = LV_GRAD_DIR_VER;
            lv_obj_set_style_bg_grad_dir(o, d, sel);
        }
        if ((n = jint(def, "bg_main_stop", -1)) >= 0) lv_obj_set_style_bg_main_stop(o, n, sel);
        if ((n = jint(def, "bg_grad_stop", -1)) >= 0) lv_obj_set_style_bg_grad_stop(o, n, sel);
    }

    if ((c = jstr(def, "arc_color"))) lv_obj_set_style_arc_color(o, parse_color(c), sel);
    if ((n = jint(def, "arc_opa", -1)) >= 0) lv_obj_set_style_arc_opa(o, (lv_opa_t)n, sel);
    if ((n = jint(def, "arc_width", -1)) >= 0) lv_obj_set_style_arc_width(o, n, sel);

    if ((n = jint(def, "transform_angle", -1)) >= 0) lv_obj_set_style_transform_angle(o, n, sel);
    if ((n = jint(def, "transform_zoom", -1)) >= 0) lv_obj_set_style_transform_zoom(o, n, sel);

    if ((c = jstr(def, "line_color"))) lv_obj_set_style_line_color(o, parse_color(c), sel);
    if ((n = jint(def, "line_width", -1)) >= 0) lv_obj_set_style_line_width(o, n, sel);
}

/* SquareLine nests every object as style/<PART>/<STATE>/{properties} */
static void apply_style(lv_obj_t *o, const cJSON *style)
{
    if (!cJSON_IsObject(style)) return;

    const cJSON *part = NULL;
    cJSON_ArrayForEach(part, style) {
        const cJSON *state = NULL;
        cJSON_ArrayForEach(state, part) {
            if (!cJSON_IsObject(state)) continue;
            const char *pn = part->string ? part->string : "MAIN";
            const char *sn = state->string ? state->string : "DEFAULT";
            apply_style_props(o, state, parse_part(pn) | parse_state(sn));
        }
    }
}

/* Positions are computed from the JSON geometry alone: LVGL does not resolve a
 * parent's size until it is laid out, which made align-based placement
 * non-deterministic.  A widget's own size is only used when the JSON declares
 * one, so content-sized labels fall back to LVGL's align (their parent's size is
 * declared, so that is stable). */
/* Widgets whose size comes from their content (labels, one-line textareas) can
 * only be placed correctly once LVGL knows their real size, i.e. after the
 * screen has been laid out. */
typedef struct {
    lv_obj_t *obj;
    lv_obj_t *scr;
    lv_align_t align;
    int x;
    int y;
    char target[32];   /* non-empty: lv_obj_align_to() against this design name */
} content_req_t;

#define MAX_CONTENT_REQ 260
static content_req_t s_content[MAX_CONTENT_REQ];
static int s_content_n;

static void queue_content(lv_obj_t *scr, lv_obj_t *o, lv_align_t a, int x, int y)
{
    if (!o) return;
    if (s_content_n >= MAX_CONTENT_REQ) {
        ESP_LOGW(TAG, "content queue full, %p left unpositioned", (void *)o);
        return;
    }
    s_content[s_content_n].obj = o;
    s_content[s_content_n].scr = scr;
    s_content[s_content_n].align = a;
    s_content[s_content_n].x = x;
    s_content[s_content_n].y = y;
    s_content[s_content_n].target[0] = '\0';
    s_content_n++;
}

/* lv_obj_align_to() needs both objects laid out, so it is deferred like the
 * content-sized placements it usually accompanies. */
static void queue_align_to(lv_obj_t *scr, lv_obj_t *o, const char *target,
                           lv_align_t a, int x, int y)
{
    if (!o || !target || !target[0] || s_content_n >= MAX_CONTENT_REQ) return;
    if (strlen(target) >= sizeof(s_content[0].target)) return;
    queue_content(scr, o, a, x, y);
    snprintf(s_content[s_content_n - 1].target, sizeof(s_content[0].target), "%s", target);
}

/* keyboard -> textarea links, resolved after the screen has been built */
#define MAX_KBD_LINKS 8
static struct {
    lv_obj_t *kbd;
    lv_obj_t *scr;
    char target[24];
} s_kbd[MAX_KBD_LINKS];
static int s_kbd_n;

static void queue_keyboard_link(lv_obj_t *scr, lv_obj_t *kbd, const char *target)
{
    if (!kbd || !target || !target[0] || s_kbd_n >= MAX_KBD_LINKS) return;
    if (strlen(target) >= sizeof(s_kbd[0].target)) return;
    s_kbd[s_kbd_n].kbd = kbd;
    s_kbd[s_kbd_n].scr = scr;
    snprintf(s_kbd[s_kbd_n].target, sizeof(s_kbd[0].target), "%s", target);
    s_kbd_n++;
}

static void settle_content(lv_obj_t *scr)
{
    if (!scr || !lv_obj_is_valid(scr)) return;

    /* Settled screens have nothing queued: skip the (up to 1 s) layout pass that
     * navigating an already-built screen would otherwise pay for again. */
    bool pending = false;
    for (int i = 0; i < s_content_n && !pending; i++) pending = (s_content[i].scr == scr);
    int64_t t0 = pending ? esp_timer_get_time() : 0;
    if (pending) lv_obj_update_layout(scr);

    /* keyboard -> textarea links can only be resolved once every child of the
     * screen exists, which is why the design's "textarea" name is queued. */
    int kkeep = 0;
    for (int i = 0; i < s_kbd_n; i++) {
        if (s_kbd[i].scr != scr) {
            s_kbd[kkeep++] = s_kbd[i];
            continue;
        }
        if (!s_kbd[i].kbd || !lv_obj_is_valid(s_kbd[i].kbd)) continue;
        lv_obj_t *t = find_named(s_kbd[i].kbd, s_kbd[i].target);
        if (!t) {
            ESP_LOGW(TAG, "keyboard target %s not found", s_kbd[i].target);
            continue;
        }
        lv_keyboard_set_textarea(s_kbd[i].kbd, t);
    }
    s_kbd_n = kkeep;

    /* Two phases: a self-alignment must be resolved before anything that is
     * aligned *to* it is positioned.  home_screen chains two levels
     * (Co2Label -> OccTimerLabel -> ModeBtn), so the dependent phase runs twice.
     * Everything is done in place: a local copy of the queue would need ~13 KB of
     * stack, which this task does not have. */
    for (int i = 0; i < s_content_n; i++) {
        if (s_content[i].scr != scr || s_content[i].target[0]) continue;
        lv_obj_t *o = s_content[i].obj;
        if (!o || !lv_obj_is_valid(o)) continue;
        lv_obj_align(o, s_content[i].align, s_content[i].x, s_content[i].y);
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < s_content_n; i++) {
            if (s_content[i].scr != scr || !s_content[i].target[0]) continue;
            lv_obj_t *o = s_content[i].obj;
            if (!o || !lv_obj_is_valid(o)) continue;
            lv_obj_t *t = find_named(o, s_content[i].target);
            if (!t) {
                if (pass == 0) ESP_LOGW(TAG, "align_to: target %s not found", s_content[i].target);
                continue;
            }
            lv_obj_align_to(o, t, s_content[i].align, s_content[i].x, s_content[i].y);
        }
    }
    int keep = 0;
    for (int i = 0; i < s_content_n; i++) {
        if (s_content[i].scr != scr) s_content[keep++] = s_content[i];
    }
    s_content_n = keep;

    uint32_t ms = pending ? (uint32_t)((esp_timer_get_time() - t0) / 1000) : 0;
    if (ms > 30) ESP_LOGI(TAG, "settle %p: %u ms", (void *)scr, (unsigned)ms);
}

/* SquareLine positions a child with lv_obj_set_align() + lv_obj_set_pos(): the
 * alignment stays *live*, so LVGL re-centres the child whenever its parent
 * changes size.  Absolute coordinates cannot follow that, and the design's
 * show/hide animations change the parent's size and y offset on every frame
 * (ui.c ShowItem_Animation animates height 100->0), which left the children of
 * such a panel behind.  LVGL resolves the alignment inside the parent's content
 * box, so the padding is applied exactly once. */
static void place_child(lv_obj_t *o, const cJSON *w)
{
    lv_obj_set_align(o, parse_align(jstr(w, "align")));
    lv_obj_set_pos(o, jint(w, "x_pos", 0), jint(w, "y_pos", 0));
}

static void apply_geometry(lv_obj_t *o, const cJSON *w, bool is_screen)
{
    if (is_screen) return;

    int wd = jint(w, "width", 0);
    int ht = jint(w, "height", 0);
    lv_obj_set_width(o, wd > 0 ? wd : LV_SIZE_CONTENT);
    lv_obj_set_height(o, ht > 0 ? ht : LV_SIZE_CONTENT);
}

static void apply_flex(lv_obj_t *o, const cJSON *w)
{
    const char *flow = jstr(w, "flex_flow");
    if (!flow) return;
    lv_flex_flow_t f = LV_FLEX_FLOW_ROW;
    if (!strcmp(flow, "column")) f = LV_FLEX_FLOW_COLUMN;
    else if (!strcmp(flow, "row_wrap")) f = LV_FLEX_FLOW_ROW_WRAP;
    else if (!strcmp(flow, "column_wrap")) f = LV_FLEX_FLOW_COLUMN_WRAP;
    lv_obj_set_flex_flow(o, f);
    lv_obj_set_flex_align(o,
                          parse_flex_align(jstr(w, "flex_main")),
                          parse_flex_align(jstr(w, "flex_cross")),
                          parse_flex_align(jstr(w, "flex_track")));
}

/* SquareLine applies the arc colour/opacity/width to the indicator as well */

/* ---------- widget creation ---------- */

static lv_obj_t *create_widget(lv_obj_t *parent, const char *sub, const cJSON *w)
{
    lv_obj_t *o = NULL;

    if (!strcmp(sub, "label")) {
        o = lv_label_create(parent);
        const char *tt = jstr(w, "text_type");
        const char *txt = (tt && !strcmp(tt, "expression")) ? "" : jstr(w, "obj_text");
        const char *ph = jstr(w, "placeholder");
        if (txt && txt[0]) lv_label_set_text(o, txt);
        else if (ph && ph[0]) lv_label_set_text(o, ph);
        else lv_label_set_text(o, " ");
        const char *lm = jstr(w, "long_mode");
        if (lm) {
            if (!strcmp(lm, "WRAP")) lv_label_set_long_mode(o, LV_LABEL_LONG_WRAP);
            else if (!strcmp(lm, "DOT")) lv_label_set_long_mode(o, LV_LABEL_LONG_DOT);
            else if (!strcmp(lm, "SCROLL")) lv_label_set_long_mode(o, LV_LABEL_LONG_SCROLL);
            else if (!strcmp(lm, "SCROLL_CIRCULAR")) lv_label_set_long_mode(o, LV_LABEL_LONG_SCROLL_CIRCULAR);
            else if (!strcmp(lm, "CLIP")) lv_label_set_long_mode(o, LV_LABEL_LONG_CLIP);
        }
    } else if (!strcmp(sub, "image") || !strcmp(sub, "imagebutton")) {
        const char *src = jstr(w, "src");
        const char *rel = jstr(w, "img_released");
        const char *prs = jstr(w, "img_pressed");
        if (!src) src = rel ? rel : prs;
        if (!src) src = prs;

        lv_image_dsc_t *d = get_image(src);
        if (!d && src) {
            ESP_LOGE(TAG, "%s: image \"%s\" could not be loaded", w->string, src);
        }

        if (!strcmp(sub, "imagebutton")) {
            /* SquareLine's imagebutton keeps a per-state source; a plain image
             * would lose the state handling (and draw nothing at all when the
             * source is unavailable). */
            o = lv_imagebutton_create(parent);
            lv_image_dsc_t *dp = get_image(prs ? prs : src);
            lv_imagebutton_set_src(o, LV_IMAGEBUTTON_STATE_RELEASED, NULL, d, NULL);
            lv_imagebutton_set_src(o, LV_IMAGEBUTTON_STATE_PRESSED, NULL, dp ? dp : d, NULL);
            lv_imagebutton_set_src(o, LV_IMAGEBUTTON_STATE_CHECKED_RELEASED, NULL, d, NULL);
            lv_imagebutton_set_src(o, LV_IMAGEBUTTON_STATE_CHECKED_PRESSED, NULL, dp ? dp : d, NULL);
        } else {
            o = lv_image_create(parent);
            if (d) lv_image_set_src(o, d);
        }
    } else if (!strcmp(sub, "button")) {
        o = lv_button_create(parent);
        const char *txt = jstr(w, "obj_text");
        if (txt && txt[0]) {
            lv_obj_t *l = lv_label_create(o);
            lv_label_set_text(l, txt);
            lv_obj_center(l);
        }
        /* SquareLine Auto/Man is CHECKABLE; JSON does not export that flag.
         * Without it the handler always reads unchecked and never stores MANUAL. */
        if (name_is_sch_automan(w->string) || name_is_sch_automan(widget_bind_name(w))) {
            lv_obj_add_flag(o, LV_OBJ_FLAG_CHECKABLE);
        }
    } else if (!strcmp(sub, "textarea")) {
        o = lv_textarea_create(parent);
        const char *tt = jstr(w, "text_type");
        const char *txt = (tt && !strcmp(tt, "expression")) ? "" : jstr(w, "obj_text");
        const char *ph = jstr(w, "placeholder");
        if (txt && txt[0]) lv_textarea_set_text(o, txt);
        if (ph && ph[0]) lv_textarea_set_placeholder_text(o, ph);
        if (jbool(w, "one_line")) lv_textarea_set_one_line(o, true);
        lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_OFF);

        /* The JSON export omits accepted_chars / max_length, but they matter:
           e.g. the runtime writes " 21.0" and Arial80 has no space glyph, so
           only the design's accepted_chars stops a tofu box being drawn. */
        const ui_json_input_t *in = ui_json_input_lookup(resolve_live_name(w, sub));
        if (!in) in = ui_json_input_lookup(w->string);
        if (in) {
            if (in->accepted && in->accepted[0]) lv_textarea_set_accepted_chars(o, in->accepted);
            if (in->max_length > 0) lv_textarea_set_max_length(o, in->max_length);
        }
    } else if (!strcmp(sub, "switch")) {
        o = lv_switch_create(parent);
    } else if (!strcmp(sub, "keyboard")) {
        o = lv_keyboard_create(parent);
        const char *km = jstr(w, "keyboard_mode");
        if (km) {
            lv_keyboard_mode_t m = LV_KEYBOARD_MODE_TEXT_LOWER;
            if (!strcmp(km, "number")) m = LV_KEYBOARD_MODE_NUMBER;
            else if (!strcmp(km, "special")) m = LV_KEYBOARD_MODE_SPECIAL;
            else if (!strcmp(km, "text_upper")) m = LV_KEYBOARD_MODE_TEXT_UPPER;
            lv_keyboard_set_mode(o, m);
        }
        register_keyboard(o);
    } else if (!strcmp(sub, "checkbox")) {
        o = lv_checkbox_create(parent);
        const char *txt = jstr(w, "obj_text");
        if (txt) lv_checkbox_set_text(o, txt);
    } else if (!strcmp(sub, "dropdown") || !strcmp(sub, "roller")) {
        const cJSON *opts = cJSON_GetObjectItem(w, "options");
        /* Sized from the list itself: the timezone dropdown is 33 entries
         * (~1.2 KB) and the old fixed 512-byte buffer silently dropped every
         * option past the 13th, so the UI could not reach most timezones. */
        char *joined = NULL;
        if (cJSON_IsArray(opts)) {
            const cJSON *it = NULL;
            size_t need = 1;
            cJSON_ArrayForEach(it, opts) {
                if (cJSON_IsString(it)) need += strlen(it->valuestring) + 1;
            }
            joined = malloc(need);
            if (joined) {
                size_t used = 0;
                cJSON_ArrayForEach(it, opts) {
                    if (!cJSON_IsString(it)) continue;
                    size_t n = strlen(it->valuestring);
                    if (used) joined[used++] = '\n';
                    memcpy(joined + used, it->valuestring, n);
                    used += n;
                }
                joined[used] = '\0';
            }
        }
        if (!strcmp(sub, "dropdown")) {
            o = lv_dropdown_create(parent);
            if (joined && joined[0]) lv_dropdown_set_options(o, joined);
            const char *dir = jstr(w, "dir");
            if (dir) {
                lv_dir_t d = LV_DIR_BOTTOM;
                if (!strcmp(dir, "left")) d = LV_DIR_LEFT;
                else if (!strcmp(dir, "right")) d = LV_DIR_RIGHT;
                else if (!strcmp(dir, "top")) d = LV_DIR_TOP;
                lv_dropdown_set_dir(o, d);
            }
        } else {
            o = lv_roller_create(parent);
            if (joined && joined[0]) lv_roller_set_options(o, joined, LV_ROLLER_MODE_NORMAL);
            if (jint(w, "selected", -1) >= 0) {
                lv_roller_set_selected(o, (uint32_t)jint(w, "selected", 0), LV_ANIM_OFF);
            }
        }
        free(joined);
    } else if (!strcmp(sub, "arc")) {
        o = lv_arc_create(parent);
        lv_arc_set_range(o, jint(w, "min", 0), jint(w, "max", 100));
        lv_arc_set_value(o, jint(w, "value", 0));
        const cJSON *bg_start = cJSON_GetObjectItem(w, "bg_start_angle");
        const cJSON *bg_end = cJSON_GetObjectItem(w, "bg_end_angle");
        if (cJSON_IsNumber(bg_start) && cJSON_IsNumber(bg_end)) {
            lv_arc_set_bg_angles(o, (uint16_t)bg_start->valueint, (uint16_t)bg_end->valueint);
        }
        const cJSON *rot = cJSON_GetObjectItem(w, "rotation");
        if (cJSON_IsNumber(rot)) lv_arc_set_rotation(o, (uint16_t)rot->valueint);
    } else if (!strcmp(sub, "calendar")) {
        o = lv_calendar_create(parent);
        int ty = jint(w, "today_year", 0);
        int tm = jint(w, "today_month", 0);
        int td = jint(w, "today_day", 0);
        if (ty > 0 && tm > 0) {
            lv_calendar_set_today_date(o, ty, tm, td);
            lv_calendar_set_showed_date(o, ty, tm);
        }
        const char *hdr = jstr(w, "header");
        if (hdr && !strcmp(hdr, "Arrow")) lv_calendar_header_arrow_create(o);
        else if (hdr && !strcmp(hdr, "Dropdown")) lv_calendar_header_dropdown_create(o);
        lv_obj_add_flag(o, LV_OBJ_FLAG_CHECKABLE);
    } else {
        /* panel, screen content and anything not modelled yet */
        o = lv_obj_create(parent);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    }
    return o;
}

/* ---------- events ---------- */

/* Names that C handlers resolve through ui_json_render_find() (WireGuard and
 * DDNS in ui_RemoteAccess.c).  The deployed JSON gives those widgets neither an
 * event target nor an anchor, so collect_targets() never registers them and the
 * lookup fails — leaving the handlers reading and writing the compiled screen,
 * which is not on the display (fields look empty, buttons appear dead). */
static bool name_is_handler_resolved(const char *name)
{
    static const char *const names[] = {
        "wg_enable", "wg_local", "wg_peer", "wg_port", "wg_status",
        "ddns_enable", "ddns_status",
        "StatusLabel", "DetailTitle", "DetailStatus", "KeyGrid",
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!strcmp(names[i], name)) return true;
    }
    /* Slot0Label .. Slot9Label — IR refresh writes these by name */
    if (!strncmp(name, "Slot", 4) && strstr(name, "Label")) return true;
    return false;
}

static void register_name(const char *name, lv_obj_t *o)
{
    if (!name || !name[0] || !o) return;
    lv_obj_t *scr = lv_obj_get_screen(o);

    /* Only names an event can address get a slot (see collect_targets) */
    bool wanted = false;
    for (int i = 0; i < s_named_count; i++) {
        if (strcmp(s_named[i].name, name) != 0) continue;
        if (!s_named[i].obj || lv_obj_get_screen(s_named[i].obj) == scr) {
            s_named[i].obj = o;
            return;
        }
        wanted = true; /* exists on another screen: may need a second slot */
    }
    if (!wanted && !name_is_handler_resolved(name)) return;

    if (s_named_count >= MAX_NAMED_OBJS) {
        ESP_LOGW(TAG, "name table full, %s not addressable", name);
        return;
    }
    snprintf(s_named[s_named_count].name, sizeof(s_named[0].name), "%s", name);
    s_named[s_named_count].obj = o;
    s_named_count++;
}

/* make a design name addressable by events and by "align_to" */
static void note_target(const char *target)
{
    if (!target || !target[0] || strlen(target) >= sizeof(s_named[0].name)) return;
    for (int i = 0; i < s_named_count; i++) {
        if (strcmp(s_named[i].name, target) == 0) return;
    }
    if (s_named_count >= MAX_NAMED_OBJS) {
        ESP_LOGW(TAG, "too many event targets, %s ignored", target);
        s_named_overflow = true;
        return;
    }
    snprintf(s_named[s_named_count].name, sizeof(s_named[0].name), "%s", target);
    s_named[s_named_count].obj = NULL;
    s_named_count++;
}

/* collect every widget name an event targets, so only those need a lookup entry */
static void collect_targets(const cJSON *n)
{
    if (!n) return;
    if (cJSON_IsArray(n)) {
        const cJSON *c = NULL;
        cJSON_ArrayForEach(c, n) collect_targets(c);
        return;
    }
    if (!cJSON_IsObject(n)) return;

    const cJSON *events = cJSON_GetObjectItem(n, "events");
    if (cJSON_IsObject(events)) {
        const cJSON *ev = NULL;
        cJSON_ArrayForEach(ev, events) {
            const cJSON *actions = cJSON_GetObjectItem(ev, "actions");
            const cJSON *a = NULL;
            cJSON_ArrayForEach(a, actions) {
                const char *act = jstr(a, "action");
                if (!act || strcmp(act, "flag_modify")) continue;
                note_target(jstr(a, "target"));
            }
        }
    }

    const cJSON *at = cJSON_GetObjectItem(n, "align_to");
    if (cJSON_IsObject(at)) note_target(jstr(at, "target"));

    /* a keyboard names the field it edits; that field must be addressable too */
    note_target(jstr(n, "textarea"));

    const cJSON *c = NULL;
    cJSON_ArrayForEach(c, n) {
        if (cJSON_IsObject(c) || cJSON_IsArray(c)) collect_targets(c);
    }
}
static lv_obj_t *find_named(lv_obj_t *scope, const char *name)
{
    if (!scope || !name || !name[0]) return NULL;
    lv_obj_t *scr = lv_obj_get_screen(scope);
    for (int i = 0; i < s_named_count; i++) {
        if (strcmp(s_named[i].name, name) != 0) continue;
        lv_obj_t *o = s_named[i].obj;
        if (o && lv_obj_get_screen(o) == scr) return o;
    }
    return NULL;
}

/* Public lookup used by handlers that hold file-static widget pointers
 * (WireGuard / DDNS): after the JSON UI takes over those pointers still refer to
 * the compiled objects, so they have to re-resolve by design name. */
lv_obj_t *ui_json_render_find(const char *name)
{
    if (!s_active || !name || !name[0]) return NULL;
    lv_obj_t *scr = lv_screen_active();
    if (!scr) return NULL;
    return find_named(scr, name);
}

static void apply_flag_req(lv_obj_t *scope, const flag_req_t *r)
{
    lv_obj_t *t = find_named(scope, r->target);
    if (!t) {
        ESP_LOGW(TAG, "flag_modify: target %s not found", r->target);
        return;
    }
    if (!strcmp(r->mode, "add")) {
        lv_obj_add_flag(t, LV_OBJ_FLAG_HIDDEN);
    } else if (!strcmp(r->mode, "remove")) {
        lv_obj_remove_flag(t, LV_OBJ_FLAG_HIDDEN);
    } else if (lv_obj_has_flag(t, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_remove_flag(t, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(t, LV_OBJ_FLAG_HIDDEN);
    }
}

static void flag_event_cb(lv_event_t *e)
{
    flag_req_t *r = lv_event_get_user_data(e);
    if (r) apply_flag_req(lv_event_get_current_target(e), r);
}

static void flag_free_cb(lv_event_t *e)
{
    free(lv_event_get_user_data(e));
}

static void flag_timer_cb(lv_timer_t *t)
{
    flag_req_t *r = lv_timer_get_user_data(t);
    if (r) {
        if (r->scope) apply_flag_req(r->scope, r);
        free(r);
    }
}

static flag_req_t *flag_req_new(const cJSON *a)
{
    const char *mode = jstr(a, "mode");
    if (!mode) mode = "toggle";
    if (strcmp(mode, "add") && strcmp(mode, "remove") && strcmp(mode, "toggle")) {
        ESP_LOGW(TAG, "flag_modify: unsupported mode %s", mode);
        return NULL;
    }
    const char *flag = jstr(a, "flag");
    if (flag && strcmp(flag, "hidden") != 0) {
        ESP_LOGW(TAG, "flag_modify: unsupported flag %s", flag);
        return NULL;
    }
    const char *target = jstr(a, "target");
    if (!target || !target[0] || strlen(target) >= sizeof(((flag_req_t *)0)->target)) return NULL;

    flag_req_t *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    snprintf(r->target, sizeof(r->target), "%s", target);
    snprintf(r->mode, sizeof(r->mode), "%s", mode);
    return r;
}

static void bind_events(lv_obj_t *o, const cJSON *w, bool bridged)
{
    const cJSON *events = cJSON_GetObjectItem(w, "events");
    if (!cJSON_IsObject(events)) return;

    const cJSON *ev = NULL;
    cJSON_ArrayForEach(ev, events) {
        const cJSON *actions = cJSON_GetObjectItem(ev, "actions");
        if (!cJSON_IsArray(actions)) continue;

        const char *when = ev->string ? ev->string : "";
        /* EEZ "ALL" only ever targets clicks in this design */
        lv_event_code_t code = LV_EVENT_CLICKED;
        bool at_build = false;
        if (!strcmp(when, "CLICKED") || !strcmp(when, "ALL")) {
            code = LV_EVENT_CLICKED;
        } else if (!strcmp(when, "VALUE_CHANGED") || !strcmp(when, "CHANGED")) {
            code = LV_EVENT_VALUE_CHANGED;
        } else if (!strcmp(when, "FOCUSED")) {
            code = LV_EVENT_FOCUSED;
        } else if (!strcmp(when, "DEFOCUSED")) {
            code = LV_EVENT_DEFOCUSED;
        } else if (!strcmp(when, "SCREEN_LOADED")) {
            /* a real LVGL event: fires every time the screen is loaded, not only
             * when it is first built (a cached splash screen must still advance) */
            code = LV_EVENT_SCREEN_LOADED;
        } else if (!strcmp(when, "READY")) {
            code = LV_EVENT_READY;
        } else if (!strcmp(when, "CANCEL")) {
            /* keyboard OK/Close: JSON flag_modify hide; also keyboard_done_cb */
            code = LV_EVENT_CANCEL;
        } else {
            ESP_LOGW(TAG, "event %s on %s ignored", when, w->string ? w->string : "?");
            continue;
        }

        const cJSON *a = NULL;
        cJSON_ArrayForEach(a, actions) {
            const char *act = jstr(a, "action");
            if (!act) continue;

            /* images, labels and screens are not clickable by default in LVGL */
            if (!at_build && code != LV_EVENT_SCREEN_LOADED && !json_flag_is_false(w, "clickable")) {
                lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
            }

            if (!strcmp(act, "screen_change")) {
                /* Slot rows inside SlotList must keep their JSON screen_change.
                 * The C handler only records the slot; it does not navigate
                 * while the JSON renderer is active. */
                const char *wn = w->string ? w->string : "";
                const char *bn = widget_bind_name(w);
                if (!strcmp(wn, "IrBack") || !strcmp(wn, "IrDetailBack") ||
                    !strcmp(wn, "ClearSlot") ||
                    (bn && (!strcmp(bn, "IrBack") || !strcmp(bn, "IrDetailBack") ||
                             !strcmp(bn, "ClearSlot")))) {
                    continue;
                }
                const char *target = jstr(a, "screen");
                if (!target || !target[0]) continue;

                nav_req_t *r = malloc(sizeof(*r));
                if (!r) continue;
                memset(r, 0, sizeof(*r));
                snprintf(r->name, sizeof(r->name), "%s", target);
                r->anim = parse_anim(jstr(a, "anim"));
                int speed = jint(a, "speed", 0);
                if (speed > JSON_NAV_MAX_MS) speed = JSON_NAV_MAX_MS;
                r->speed = speed;
                int delay = jint(a, "delay", 0);
                r->delay = delay;

                if (!at_build) {
                    lv_obj_add_event_cb(o, code == LV_EVENT_SCREEN_LOADED ? nav_loaded_cb : nav_clicked_cb,
                                        code, r);
                    lv_obj_add_event_cb(o, nav_free_cb, LV_EVENT_DELETE, r);
                } else {
                    /* always go through a timer: the screen is still being built */
                    uint32_t d = delay > 0 ? (uint32_t)delay : 1;
                    lv_timer_t *t = lv_timer_create(nav_timer_cb, d, r);
                    if (t) lv_timer_set_repeat_count(t, 1);
                    else free(r);
                }
            } else if (!strcmp(act, "flag_modify")) {
                /* a compiled handler for this widget already applies the same
                 * flags; running both would toggle twice and cancel out */
                if (bridged) continue;
                flag_req_t *r = flag_req_new(a);
                if (!r) continue;
                if (!at_build) {
                    lv_obj_add_event_cb(o, flag_event_cb, code, r);
                    lv_obj_add_event_cb(o, flag_free_cb, LV_EVENT_DELETE, r);
                } else {
                    /* deferred: the target may not exist yet while building */
                    r->scope = o;
                    lv_timer_t *t = lv_timer_create(flag_timer_cb, 1, r);
                    if (t) lv_timer_set_repeat_count(t, 1);
                    else free(r);
                }
            } else if (!strcmp(act, "call")) {
                /* forward-compatible: {"action":"call","function":"UpdateWifiConfig"} */
                const char *fname = jstr(a, "function");
                ui_json_event_fn fn = ui_json_events_lookup(fname);
                if (!fn) {
                    ESP_LOGW(TAG, "call action: unknown function %s", fname ? fname : "?");
                    continue;
                }
                lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_add_event_cb(o, bridge_event_cb, at_build ? LV_EVENT_CLICKED : code, (void *)fn);
            } else {
                ESP_LOGW(TAG, "action %s ignored", act);
            }
        }
    }
}

/* ---------- screen building ---------- */

static void build_children(lv_obj_t *parent, const cJSON *children)
{
    const cJSON *w = NULL;
    cJSON_ArrayForEach(w, children) {
        const char *sub = jstr(w, "sub_type");
        if (!sub) continue;

        lv_obj_t *o = create_widget(parent, sub, w);
        if (!o) continue;

        const char *live = resolve_live_name(w, sub);
        /* JSON key may be a hub rename; live is the SquareLine name. */
        ui_json_bind_apply(live, o);
        if (w->string && live && strcmp(w->string, live) != 0) {
            ui_json_bind_apply(w->string, o);
        }
        register_name(w->string, o);
        if (live && live[0] && (!w->string || strcmp(w->string, live) != 0)) {
            register_name(live, o);
        }

        if (jbool(w, "no_default_style")) lv_obj_remove_style_all(o);
        if (jbool(w, "hidden")) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);

        apply_geometry(o, w, false);
        {
            const cJSON *st = cJSON_GetObjectItem(w, "style");
            if (!st) {
                const cJSON *ls = cJSON_GetObjectItem(w, "localStyles");
                if (cJSON_IsObject(ls)) st = cJSON_GetObjectItem(ls, "definition");
            }
            apply_style(o, st);
            /* hub/export may put text_font on the widget itself, not in style */
            apply_style_props(o, w, LV_PART_MAIN | LV_STATE_DEFAULT);
        }
        inherit_flags(o, live ? live : w->string);
        apply_flex(o, w);

        const bool one_line_ta = !strcmp(sub, "textarea") && jbool(w, "one_line");

        /* "align_to": SquareLine's lv_obj_align_to() against a sibling; resolved
         * after layout like every other position that depends on a size. */
        const cJSON *at = cJSON_GetObjectItem(w, "align_to");
        if (cJSON_IsObject(at)) {
            queue_align_to(lv_obj_get_screen(o), o, jstr(at, "target"),
                           parse_align_out(jstr(at, "align")),
                           jint(at, "x_pos", 0), jint(at, "y_pos", 0));
        }
        /* one-line textareas are rebuilt as LV_SIZE_CONTENT, so their declared
         * height is not the height they will have: place them after layout */
        else if (one_line_ta || jint(w, "width", 0) <= 0 || jint(w, "height", 0) <= 0) {
            queue_content(lv_obj_get_screen(o), o, parse_align(jstr(w, "align")),
                          jint(w, "x_pos", 0), jint(w, "y_pos", 0));
        } else {
            place_child(o, w);
        }
        if (!strcmp(sub, "textarea") && jbool(w, "one_line")) lv_obj_set_height(o, LV_SIZE_CONTENT);

        const cJSON *sc = cJSON_GetObjectItem(w, "scrollable");
        if (cJSON_IsBool(sc)) {
            if (cJSON_IsTrue(sc)) lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLLABLE);
            else lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        }
        const char *sd = jstr(w, "scroll_dir");
        if (sd) {
            /* the exported JSON uses upper case (LV_DIR_*), the front end lower case */
            char dir[12];
            size_t di = 0;
            for (; di < sizeof(dir) - 1 && sd[di]; di++) {
                char c = sd[di];
                dir[di] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
            }
            dir[di] = '\0';
            lv_dir_t d = LV_DIR_ALL;
            if (!strcmp(dir, "none")) d = LV_DIR_NONE;
            else if (!strcmp(dir, "hor")) d = LV_DIR_HOR;
            else if (!strcmp(dir, "ver")) d = LV_DIR_VER;
            else if (!strcmp(dir, "left")) d = LV_DIR_LEFT;
            else if (!strcmp(dir, "right")) d = LV_DIR_RIGHT;
            else if (!strcmp(dir, "top")) d = LV_DIR_TOP;
            else if (!strcmp(dir, "bottom")) d = LV_DIR_BOTTOM;
            lv_obj_set_scroll_dir(o, d);
        }

        const char *sbm = jstr(w, "scrollbar_mode");
        if (sbm) {
            lv_scrollbar_mode_t m = LV_SCROLLBAR_MODE_AUTO;
            if (!strcmp(sbm, "off")) m = LV_SCROLLBAR_MODE_OFF;
            else if (!strcmp(sbm, "on")) m = LV_SCROLLBAR_MODE_ON;
            else if (!strcmp(sbm, "active")) m = LV_SCROLLBAR_MODE_ACTIVE;
            lv_obj_set_scrollbar_mode(o, m);
        }
        const char *sny = jstr(w, "scroll_snap_y");
        if (sny) {
            lv_scroll_snap_t s = LV_SCROLL_SNAP_NONE;
            if (!strcmp(sny, "start")) s = LV_SCROLL_SNAP_START;
            else if (!strcmp(sny, "end")) s = LV_SCROLL_SNAP_END;
            else if (!strcmp(sny, "center")) s = LV_SCROLL_SNAP_CENTER;
            lv_obj_set_scroll_snap_y(o, s);
        }
        if (!strcmp(sub, "keyboard")) queue_keyboard_link(lv_obj_get_screen(o), o, jstr(w, "textarea"));

        const bool bridged = ui_json_events_lookup(live) != NULL ||
                             ui_json_events_lookup(w->string) != NULL;
        bind_events(o, w, bridged);

        const cJSON *kids = cJSON_GetObjectItem(w, "children");
        if (kids) build_children(o, kids);

        if (!strcmp(sub, "textarea")) {
            /* Display-only value fields (Target, room temp, clock): JSON
             * exports clickable/click_focusable false.  Do not attach the
             * keyboard and hide the LVGL caret. */
            if (json_flag_is_false(w, "clickable") || json_flag_is_false(w, "click_focusable")) {
                hide_textarea_caret(o);
                watch_focus(live ? live : w->string, o);
            } else {
                lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_add_event_cb(o, textarea_clicked_cb, LV_EVENT_CLICKED, NULL);
            }
        } else if (!strcmp(sub, "keyboard")) {
            lv_obj_add_event_cb(o, keyboard_done_cb, LV_EVENT_READY, NULL);
            lv_obj_add_event_cb(o, keyboard_done_cb, LV_EVENT_CANCEL, NULL);
            /* forward-compatible: JSON may name the textarea this keyboard drives */
            const char *kt = jstr(w, "textarea");
            if (!kt) kt = jstr(w, "target");
            if (kt && kt[0]) {
                int target_index = 0;
                while (target_index < s_kb_target_count &&
                       s_kb_targets[target_index].kb) {
                    target_index++;
                }
                if (target_index == s_kb_target_count &&
                    s_kb_target_count < MAX_KB_TARGETS) {
                    s_kb_target_count++;
                }
                if (target_index < MAX_KB_TARGETS) {
                    kb_target_t *r = &s_kb_targets[target_index];
                    r->kb = o;
                    r->scope = o;
                    snprintf(r->target, sizeof(r->target), "%s", kt);
                    r->timer = lv_timer_create(kb_target_timer_cb, 1, r);
                    if (r->timer) lv_timer_set_repeat_count(r->timer, 1);
                }
            }
        }

        /* compiled behaviour for this design name (save/apply/scan/set mode…) */
        bridge_attach(o, live);
        if (!ui_json_events_lookup(live) && w->string) bridge_attach(o, w->string);
        int slot_i = slot_index_from_name(live);
        if (slot_i < 0) slot_i = slot_index_from_name(w->string);
        if (slot_i >= 0) {
            lv_obj_add_event_cb(o, ui_ir_json_slot_clicked, LV_EVENT_CLICKED,
                                (void *)(uintptr_t)slot_i);
        }
        apply_json_flags(o, w);

#if UI_JSON_DEBUG_LAYOUT
        dbg_add(w->string, o);
#endif
    }
}

static lv_obj_t *build_screen(const char *name)
{
    char *buf = NULL;
    size_t len = 0;
    if (screen_txn_read_active("screens", name, &buf, &len) != ESP_OK || !buf) {
        ESP_LOGW(TAG, "screen %s not found", name);
        return NULL;
    }

    cJSON *root = cJSON_ParseWithLength(buf, len);
    free(buf);
    if (!root) {
        ESP_LOGE(TAG, "screen %s: invalid JSON", name);
        return NULL;
    }
    snprintf(s_building, sizeof(s_building), "%s", name);

    lv_obj_t *scr = lv_obj_create(NULL);
    if (!scr) {
        cJSON_Delete(root);
        return NULL;
    }
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(scr, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_display_t *disp = lv_obj_get_display(scr);
    if (disp) {
        lv_obj_set_size(scr, lv_display_get_horizontal_resolution(disp),
                        lv_display_get_vertical_resolution(disp));
    }

    json_wallpaper_install();
    json_screen_no_bg(scr);

    const cJSON *widgets = cJSON_GetObjectItem(root, "widgets");
    collect_targets(root);
#if UI_JSON_DEBUG_LAYOUT
    s_dbg_n = 0;
    snprintf(s_dbg_screen, sizeof(s_dbg_screen), "%s", name);
#endif
    const cJSON *top = NULL;
    cJSON_ArrayForEach(top, widgets) {
        const cJSON *kids = cJSON_GetObjectItem(top, "children");
        if (kids) build_children(scr, kids);

        const cJSON *style = cJSON_GetObjectItem(top, "style");
        if (style) apply_style(scr, style);
        register_name(top->string, scr);
        bind_events(scr, top, ui_json_events_lookup(top->string) != NULL);
        bridge_attach(scr, top->string);
    }
    json_screen_no_bg(scr);
    apply_screen_root(scr, root);
    lv_obj_add_event_cb(scr, json_intro_cb, LV_EVENT_SCREEN_LOADED, NULL);

    /* Position everything whose place depends on a measured size.  Doing it here
     * rather than after the screen is shown means the *prewarmed* screens are
     * positioned too — they are never navigated to before a tap, and leaving
     * their requests queued overflowed the queue, so the last screens of the
     * deployed set (holiday_calender, wireguard, ddns) rendered their
     * content-sized labels at the parent's origin. */
    cJSON_Delete(root);
    s_building[0] = '\0';
    settle_content(scr);
    ESP_LOGI(TAG, "built screen %s", name);
#if UI_JSON_DEBUG_LAYOUT
    s_dbg_built = scr;
    if (s_dbg_on) {
        /* The screen load animation is up to 600 ms and the design's own entry
         * animations start up to 1 s after SCREEN_LOADED and run for 2 s, so the
         * first dump (1200 ms) still catches a running animation while the
         * second one (6000 ms) is the settled geometry the audit compares. */
        lv_timer_t *t1 = lv_timer_create(dbg_dump_cb, 1200, scr);
        if (t1) lv_timer_set_repeat_count(t1, 1);
        lv_timer_t *t2 = lv_timer_create(dbg_dump_cb, 6000, scr);
        if (t2) lv_timer_set_repeat_count(t2, 1);
    }
#endif
    return scr;
}

static lv_obj_t *get_screen(const char *name)
{
    for (int i = 0; i < s_screen_count; i++) {
        if (!strcmp(s_screens[i].name, name)) return s_screens[i].scr;
    }
    lv_obj_t *scr = build_screen(name);
    if (!scr) return NULL;
    if (s_screen_count < MAX_SCREENS) {
        snprintf(s_screens[s_screen_count].name, sizeof(s_screens[s_screen_count].name), "%s", name);
        s_screens[s_screen_count].scr = scr;
        s_screen_count++;
    }
    return scr;
}

/* ---------- cache management ---------- */

static void free_images(void)
{
    if (s_wallpaper_img && lv_obj_is_valid(s_wallpaper_img)) {
        lv_image_set_src(s_wallpaper_img, NULL);
    }
    for (int i = 0; i < s_image_count; i++) {
        lv_image_cache_drop(&s_images[i].dsc);
        lv_image_header_cache_drop(&s_images[i].dsc);
        if (s_images[i].pixels) heap_caps_free(s_images[i].pixels);
        s_images[i].pixels = NULL;
    }
    s_image_count = 0;
}

static void delete_screens(void)
{
    if (s_nav_unlock_tmr) {
        lv_timer_delete(s_nav_unlock_tmr);
        s_nav_unlock_tmr = NULL;
    }
    s_nav_lock = false;
    s_nav_qvalid = false;
    /* widgets referenced by name from the runtime code go back to the compiled
     * objects so those pointers never dangle */
    ui_json_bind_restore();
    s_named_count = 0;
    s_content_n = 0;
    s_kbd_n = 0;
    s_prewarm_count = 0;
    s_prewarm_at = 0;
    s_prewarm_done = false;
    s_prewarm_last = 0;
#if UI_JSON_DEBUG_LAYOUT
    s_watch_n = 0;
#endif
    for (int i = 0; i < s_screen_count; i++) {
        if (s_screens[i].scr) {
            forget_screen_keyboard_refs(s_screens[i].scr);
            lv_obj_delete(s_screens[i].scr);
        }
        s_screens[i].scr = NULL;
    }
    s_keyboard_count = 0;
    s_kb_target_count = 0;
    s_screen_count = 0;
}

static int find_cached(const char *name)
{
    for (int i = 0; i < s_screen_count; i++) {
        if (!strcmp(s_screens[i].name, name)) return i;
    }
    return -1;
}

static void drop_cached_index(int i)
{
    if (i < 0 || i >= s_screen_count) return;
    if (s_screens[i].scr && lv_obj_is_valid(s_screens[i].scr)) {
        forget_screen_keyboard_refs(s_screens[i].scr);
        lv_obj_delete(s_screens[i].scr);
    }
    for (int j = i; j < s_screen_count - 1; j++) {
        s_screens[j] = s_screens[j + 1];
    }
    s_screen_count--;
    s_screens[s_screen_count].scr = NULL;
    s_screens[s_screen_count].name[0] = '\0';
}

static void invalidate_images_cb(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_images_stale = true;
    taskEXIT_CRITICAL(&s_lock);
}

static void invalidate_screen_cb(const char *name)
{
    if (!name || !name[0]) {
        taskENTER_CRITICAL(&s_lock);
        s_reload = true;
        taskEXIT_CRITICAL(&s_lock);
        return;
    }
    taskENTER_CRITICAL(&s_lock);
    for (int i = 0; i < s_dirty_n; i++) {
        if (!strcmp(s_dirty[i], name)) {
            taskEXIT_CRITICAL(&s_lock);
            return;
        }
    }
    if (s_dirty_n < DIRTY_MAX) {
        snprintf(s_dirty[s_dirty_n], sizeof(s_dirty[0]), "%s", name);
        s_dirty_n++;
    } else {
        s_reload = true;
    }
    taskEXIT_CRITICAL(&s_lock);
}

static void apply_dirty(void)
{
    char names[DIRTY_MAX][64];
    int n = 0;
    char current[64];

    taskENTER_CRITICAL(&s_lock);
    n = s_dirty_n;
    for (int i = 0; i < n; i++) {
        snprintf(names[i], sizeof(names[i]), "%s", s_dirty[i]);
    }
    s_dirty_n = 0;
    snprintf(current, sizeof(current), "%s", s_current);
    taskEXIT_CRITICAL(&s_lock);
    if (n <= 0) return;

    bool rebuild_current = false;
    lv_obj_t *blank = NULL;
    lv_obj_t *active = lv_screen_active();

    for (int i = 0; i < n; i++) {
        if (current[0] && !strcmp(names[i], current)) {
            rebuild_current = true;
        }
        int idx = find_cached(names[i]);
        if (idx < 0) {
            ESP_LOGI(TAG, "invalidated %s (not cached)", names[i]);
            continue;
        }
        if (s_screens[idx].scr == active && !blank) {
            blank = lv_obj_create(NULL);
            if (blank) {
                json_screen_no_bg(blank);
                lv_screen_load(blank);
                active = blank;
            }
        }
        drop_cached_index(idx);
        ESP_LOGI(TAG, "invalidated cached screen %s", names[i]);
    }

    /* Dropping one screen must not unbind the other fourteen: restore-all
     * pointed ui_WifiEnSw etc. at the compiled originals (NULL in JSON-only
     * firmware) and the next Wi-Fi refresh hung in lv_obj_add_state. */
    ui_json_bind_prune_invalid();
    {
        int w = 0;
        for (int i = 0; i < s_named_count; i++) {
            if (s_named[i].obj && lv_obj_is_valid(s_named[i].obj)) {
                s_named[w++] = s_named[i];
            }
        }
        s_named_count = w;
    }

    if (rebuild_current && s_active) {
        lv_obj_t *scr = get_screen(current);
        if (scr) {
            lv_screen_load(scr);
            settle_content(scr);
            set_current(current);
            set_build_ok(true);
            set_error("");
            ESP_LOGI(TAG, "JSON UI refreshed: %s", current);
        } else {
            ESP_LOGE(TAG, "failed to rebuild %s", current);
        }
    } else {
        ESP_LOGI(TAG, "updated %d screen(s) in flash (not the one on LCD — open that screen or reboot to see it)", n);
    }
    if (blank && lv_obj_is_valid(blank) && lv_screen_active() != blank) {
        lv_obj_delete(blank);
    }
}

/* ---------- apply ---------- */

static const char *start_screen_name(void)
{
    const char *start = screen_txn_start_screen();
    if (start && start[0]) return start;
    return "start_up_screen";
}

static bool boot_ui(void)
{
    const char *start = start_screen_name();
    lv_obj_t *scr = build_screen(start);
    if (!scr) {
        set_build_ok(false);
        set_error("failed to build start screen");
        set_active(false);
        return false;
    }
    lv_screen_load(scr);
    settle_content(scr);
    if (s_wait_scr && s_wait_scr != scr && lv_obj_is_valid(s_wait_scr)) {
        lv_obj_delete(s_wait_scr);
        s_wait_scr = NULL;
    }
    snprintf(s_screens[0].name, sizeof(s_screens[0].name), "%s", start);
    s_screens[0].scr = scr;
    s_screen_count = 1;

    set_current(start);
    set_build_ok(true);
    set_error("");
    set_active(true);
    ESP_LOGI(TAG, "JSON UI active: %s", start);
    return true;
}

static void rebuild_current_screen(const char *name)
{
    lv_obj_t *blank = lv_obj_create(NULL);
    if (blank) {
        json_screen_no_bg(blank);
        lv_screen_load(blank);
    }
    delete_screens();
    free_images();

    lv_obj_t *scr = build_screen(name);
    if (!scr) {
        set_build_ok(false);
        set_error("failed to rebuild current screen");
        set_active(false);
        if (blank) lv_obj_delete(blank);
        ESP_LOGE(TAG, "image refresh failed");
        show_compiled_ui();
        return;
    }

    lv_screen_load(scr);
    settle_content(scr);
    if (blank) lv_obj_delete(blank);

    snprintf(s_screens[0].name, sizeof(s_screens[0].name), "%s", name);
    s_screens[0].scr = scr;
    s_screen_count = 1;

    set_current(name);
    set_build_ok(true);
    set_error("");
    set_active(true);
    ESP_LOGI(TAG, "JSON UI image cache refreshed: %s", name);
}

static void reload_ui(void)
{
    const char *start = start_screen_name();

    /* hold the display while everything is rebuilt */
    lv_obj_t *blank = lv_obj_create(NULL);
    if (blank) {
        json_screen_no_bg(blank);
        lv_screen_load(blank);
    }
    delete_screens();
    free_images();

    lv_obj_t *scr = build_screen(start);
    if (!scr) {
        set_build_ok(false);
        set_error("failed to build start screen");
        set_active(false);
        if (blank) lv_obj_delete(blank);
        ESP_LOGE(TAG, "reload failed");
        show_compiled_ui();
        return;
    }

    lv_screen_load(scr);
    settle_content(scr);
    if (blank) lv_obj_delete(blank);

    snprintf(s_screens[0].name, sizeof(s_screens[0].name), "%s", start);
    s_screens[0].scr = scr;
    s_screen_count = 1;

    set_current(start);
    set_build_ok(true);
    set_error("");
    set_active(true);
    ESP_LOGI(TAG, "JSON UI reloaded: %s", start);
}

/* ---------- hooks / public API ---------- */

static void status_cb(screen_ui_status_t *out)
{
    if (!out) return;
    taskENTER_CRITICAL(&s_lock);
    out->ui_json = s_active;
    out->build_ok = s_build_ok;
    out->forced_compiled = (s_mode == UI_MODE_COMPILED);
    snprintf(out->mode, sizeof(out->mode), "%s",
             s_mode == UI_MODE_AUTO ? "auto" :
             s_mode == UI_MODE_JSON ? "json" : "compiled");
    out->mode_failed = s_mode_failed;
    snprintf(out->screen, sizeof(out->screen), "%s", s_current);
    snprintf(out->last_error, sizeof(out->last_error), "%s", s_error);
    taskEXIT_CRITICAL(&s_lock);
}

/* ---------- JSON / compiled switch (persisted in NVS) ---------- */

#define UI_NVS_NS "ui_mode"

static void mode_load(void)
{
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t v = 0;
    if (nvs_get_u8(h, "mode", &v) == ESP_OK && v <= UI_MODE_COMPILED) {
        s_mode = (ui_mode_t)v;
    } else if (nvs_get_u8(h, "compiled", &v) == ESP_OK) {
        /* older firmware stored a boolean: keep whatever the unit was using */
        s_mode = v ? UI_MODE_COMPILED : UI_MODE_JSON;
    }
    nvs_close(h);
    ESP_LOGI(TAG, "UI mode: %s", s_mode == UI_MODE_AUTO ? "auto" :
                                 s_mode == UI_MODE_JSON ? "json" : "compiled");
}

static void mode_store(ui_mode_t mode)
{
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "mode", (uint8_t)mode);
    nvs_commit(h);
    nvs_close(h);
}

static int mode_set(int mode)
{
    /* Hook values: 0 json, 1 compiled, 2 auto. */
    ui_mode_t m = UI_MODE_JSON;
    if (mode == 1) m = UI_MODE_COMPILED;
    else if (mode == 2) m = UI_MODE_AUTO;
    mode_store(m);
    s_mode_failed = false;

    taskENTER_CRITICAL(&s_lock);
    bool already = (s_mode == m && !s_reload);
    s_mode = m;
    if (!already) {
        s_reload = true;
    }
    taskEXIT_CRITICAL(&s_lock);

    ESP_LOGI(TAG, "UI mode -> %s",
             m == UI_MODE_AUTO ? "auto" : m == UI_MODE_JSON ? "json" : "compiled");
    return (m == UI_MODE_COMPILED) ? 1 : 0;
}

/* JSON failed to build: keep a placeholder, never a SquareLine screen. */
static void show_compiled_ui(void)
{
    delete_screens();
    free_images();
    set_active(false);
    set_current("");
    set_build_ok(false);
    const char *msg = s_error[0] ? s_error : "Loading UI...";
    if (s_wait_scr && lv_obj_is_valid(s_wait_scr)) {
        lv_obj_t *lbl = lv_obj_get_child(s_wait_scr, 0);
        if (lbl) {
            lv_label_set_text(lbl, msg);
        }
        lv_screen_load(s_wait_scr);
        return;
    }
    s_wait_scr = lv_obj_create(NULL);
    if (s_wait_scr) {
        json_wallpaper_install();
        json_screen_no_bg(s_wait_scr);
        lv_obj_t *lbl = lv_label_create(s_wait_scr);
        lv_label_set_text(lbl, msg);
        lv_obj_center(lbl);
        lv_screen_load(s_wait_scr);
    }
}

static bool apply_cb(const char *slot, int revision)
{
    (void)slot;
    (void)revision;
    taskENTER_CRITICAL(&s_lock);
    s_reload = true;
    taskEXIT_CRITICAL(&s_lock);
    return true;
}

void ui_json_render_register(void)
{
    mode_load();
    json_wallpaper_install();
    ui_json_bind_snapshot();
    screen_deploy_set_ui_hooks(status_cb, apply_cb);
    screen_deploy_set_ui_mode_hook(mode_set);
    screen_deploy_set_ui_invalidate_hook(invalidate_screen_cb);
    screen_deploy_set_ui_images_hook(invalidate_images_cb);
    screen_deploy_set_ui_goto_hook(ui_json_render_goto);
#if UI_JSON_DEBUG_LAYOUT
    screen_deploy_set_ui_debug_hook(dbg_set);
#endif

    /* independent of the LVGL task, so it still fires when that task hangs */
    const esp_timer_create_args_t wd = {
        .callback = watchdog_cb,
        .name = "ui_json_wd",
    };
    esp_timer_handle_t h = NULL;
    if (esp_timer_create(&wd, &h) == ESP_OK) {
        esp_timer_start_periodic(h, 2000 * 1000);
    } else {
        ESP_LOGW(TAG, "could not start the UI fallback watchdog");
    }
}
bool ui_json_render_active(void)
{
    return s_active;
}

bool ui_json_render_busy(void)
{
    return s_nav_lock;
}

uint32_t ui_json_render_generation(void)
{
    taskENTER_CRITICAL(&s_lock);
    uint32_t generation = s_screen_generation;
    taskEXIT_CRITICAL(&s_lock);
    return generation;
}

bool ui_json_render_goto(const char *screen_name)
{
    if (!screen_name || !screen_name[0]) return false;
    if (strlen(screen_name) >= sizeof(s_goto)) return false;
    taskENTER_CRITICAL(&s_lock);
    snprintf(s_goto, sizeof(s_goto), "%s", screen_name);
    s_goto_req = true;
    taskEXIT_CRITICAL(&s_lock);
    return true;
}

/* The per-screen data refresh in lv_UserPeram.c dispatches on pointer identity
 * (current_Screen == ui_WifiConfig, …). In JSON mode the active screen is a
 * runtime-built object, so report the compiled screen the JSON one stands in
 * for — that keeps every refresh/scan handler running. */
lv_obj_t *ui_json_render_compiled_screen(lv_obj_t *active)
{
    if (!s_active || !active) return active;

    const char *name = NULL;
    taskENTER_CRITICAL(&s_lock);
    name = s_current;
    taskEXIT_CRITICAL(&s_lock);
    if (!name[0]) return active;

    if (!strcmp(name, "home_screen")) return ui_HomeScreen;
    if (!strcmp(name, "main_menu")) return ui_MainMenu;
    if (!strcmp(name, "wifi_config")) return ui_WifiConfig;
    if (!strcmp(name, "network_config")) return ui_NetworkConfig;
    if (!strcmp(name, "protocols")) return ui_Protocols;
    if (!strcmp(name, "parameters")) return ui_Parameters;
    if (!strcmp(name, "schedule_screen")) return ui_ScheduleScreen;
    if (!strcmp(name, "schedule_edit_screen")) return ui_ScheduleEditScreen;
    if (!strcmp(name, "time")) return ui_Time;
    if (!strcmp(name, "ddns_screen")) return ui_DdnsScreen;
    if (!strcmp(name, "wireguard_screen")) return ui_WireGuardScreen;
    if (!strcmp(name, "holiday_calender_screen")) return ui_HolidayCalenderScreen;
    if (!strcmp(name, "start_up_screen")) return ui_StartUpScreen;
    if (!strcmp(name, "ir_blaster_screen")) return ui_IrBlaster;
    if (!strcmp(name, "ir_slot_detail_screen")) return ui_IrSlotDetail;
    return active;
}

/* ---------- background prewarm ---------- */

static bool is_cached(const char *name)
{
    for (int i = 0; i < s_screen_count; i++) {
        if (!strcmp(s_screens[i].name, name)) return true;
    }
    return false;
}

static void prewarm_reset(void)
{
    s_prewarm_count = 0;
    s_prewarm_at = 0;
    s_prewarm_done = false;
    s_prewarm_last = 0;
    size_t n = 0;
    if (screen_txn_list_active("screens", s_prewarm, PREWARM_MAX, &n) != ESP_OK) return;
    s_prewarm_count = (int)(n > PREWARM_MAX ? PREWARM_MAX : n);
    if (s_prewarm_count) ESP_LOGI(TAG, "prewarm: %d screen(s) queued", s_prewarm_count);
}

static void prewarm_service(void)
{
    if (!s_active || !s_boot_done || s_prewarm_done) return;
#if UI_JSON_DEBUG_LAYOUT
    /* a background build would interleave its own dump with the one the tool is
     * waiting for, and thirteen cached screens leave no headroom for the
     * diagnostics */
    if (s_dbg_on) return;
#endif
    if (s_nav_lock) return;
    if (s_prewarm_count == 0) {
        prewarm_reset();
        return;
    }
    if (s_prewarm_at >= s_prewarm_count) {
        s_prewarm_done = true;
        ESP_LOGI(TAG, "prewarm: all %d screen(s) built", s_prewarm_count);
        return;
    }
    /* never put a build between a tap and its screen */
    if (s_goto_req || s_reload) return;
    if (xTaskGetTickCount() - s_last_nav < pdMS_TO_TICKS(PREWARM_IDLE_MS)) return;
    /* one build, then let the UI breathe: each build blocks the LVGL task for
     * 0.1-6 s, so a burst of thirteen would make the panel feel stuck */
    if (s_prewarm_last && xTaskGetTickCount() - s_prewarm_last < pdMS_TO_TICKS(PREWARM_GAP_MS)) return;

    const char *name = s_prewarm[s_prewarm_at++];
    if (is_cached(name)) return;
    ESP_LOGI(TAG, "prewarm: building %s (%d/%d)", name, s_prewarm_at, s_prewarm_count);
    get_screen(name);
    s_prewarm_last = xTaskGetTickCount();
}

/* ---------- fallback watchdog ---------- */

/* JSON rendering runs inside the LVGL task, so a hang there cannot be unwound
 * from inside it.  This timer runs on the esp_timer task: if the renderer loop
 * has not run for WATCHDOG_STALL_MS it reboots, and only the *second* stall in a
 * row switches the unit permanently to the compiled UI (a one-off slow rebuild
 * must not silently override the user's "auto"/"json" choice).  The threshold is
 * far above the slowest screen build (~7 s) and the check only arms once the UI
 * is fully booted and prewarmed. */
#define WATCHDOG_STALL_MS 30000
#define BOOT_FAIL_LIMIT 3
#define STALL_LIMIT 2

static void watchdog_cb(void *arg)
{
    (void)arg;
    if (!s_active || !s_boot_done || !s_prewarm_done) return;  /* booting/rebuilding */
    TickType_t last = s_service_tick;
    if (last == 0) return;
    if (xTaskGetTickCount() - last < pdMS_TO_TICKS(WATCHDOG_STALL_MS)) return;

    uint8_t n = 0;
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_get_u8(h, "stall", &n) != ESP_OK) n = 0;
        if (n < 255) n++;
        nvs_set_u8(h, "stall", n);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGE(TAG, "JSON UI did not service for %d ms (strike %d/%d) - restarting",
             WATCHDOG_STALL_MS, (int)n, STALL_LIMIT);
    if (n >= STALL_LIMIT) {
        s_mode_failed = true;
    }
    esp_restart();
}

static void boot_fail_note(void)
{
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    uint8_t n = 0;
    if (nvs_get_u8(h, "bootfail", &n) != ESP_OK) n = 0;
    if (n < 255) n++;
    nvs_set_u8(h, "bootfail", n);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGW(TAG, "JSON start screen failed %d time(s)", (int)n);
    if (n >= BOOT_FAIL_LIMIT) {
        ESP_LOGE(TAG, "JSON start screen still failing; will keep retrying");
        s_mode_failed = true;
    }
}

static void boot_ok_note(void)
{
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    uint8_t n = 0;
    bool clean = (nvs_get_u8(h, "bootfail", &n) != ESP_OK || n == 0);
    uint8_t s = 0;
    clean = clean && (nvs_get_u8(h, "stall", &s) != ESP_OK || s == 0);
    if (clean) {
        nvs_close(h);
        return;
    }
    nvs_set_u8(h, "bootfail", 0);
    nvs_set_u8(h, "stall", 0);
    nvs_commit(h);
    nvs_close(h);
}

void ui_json_render_service(void)
{
    watch_poll();
    if (!screen_txn_is_ready()) return;

    static TickType_t next_boot_try;
    static int boot_tries;

    s_service_tick = xTaskGetTickCount();

    bool reload = false;

    taskENTER_CRITICAL(&s_lock);
    if (s_reload) {
        s_reload = false;
        reload = true;
    }
    taskEXIT_CRITICAL(&s_lock);

    if (reload) {
        s_boot_done = true;
        if (!json_mode_wanted()) {
            show_compiled_ui();
            return;
        }
        reload_ui();
        return;
    }

    bool images_stale = false;
    taskENTER_CRITICAL(&s_lock);
    if (s_images_stale && !s_nav_lock) {
        s_images_stale = false;
        images_stale = true;
    }
    taskEXIT_CRITICAL(&s_lock);
    if (images_stale) {
        if (!json_mode_wanted()) {
            free_images();
        } else {
            char cur[sizeof(s_current)];
            snprintf(cur, sizeof(cur), "%s", s_current[0] ? s_current : start_screen_name());
            rebuild_current_screen(cur);
        }
        return;
    }

    bool has_dirty = false;
    taskENTER_CRITICAL(&s_lock);
    has_dirty = (s_dirty_n > 0);
    taskEXIT_CRITICAL(&s_lock);
    if (has_dirty && !s_nav_lock) {
        apply_dirty();
    }

    if (!json_mode_wanted()) {
        if (!s_boot_done) {
            show_compiled_ui();
        }
        return;
    }

    /* deferred navigation requested over REST */
    if (s_goto_req) {
        char target[sizeof(s_goto)];
        taskENTER_CRITICAL(&s_lock);
        snprintf(target, sizeof(target), "%s", s_goto);
        s_goto_req = false;
        taskEXIT_CRITICAL(&s_lock);
        navigate(target, LV_SCREEN_LOAD_ANIM_NONE, 0, 0);
    }

    /* The store becomes "ready" before the default screens are seeded, so the
     * first build may run too early. Keep retrying; there is no SquareLine UI. */
    if (!s_boot_done &&
        (boot_tries == 0 || xTaskGetTickCount() >= next_boot_try)) {
        if (boot_tries < 100) {
            boot_tries++;
        }
        if (boot_ui()) {
            s_boot_done = true;
            boot_ok_note();
        } else {
            next_boot_try = xTaskGetTickCount() + pdMS_TO_TICKS(1000);
            boot_fail_note();
            show_compiled_ui();
        }
    }

    prewarm_service();
}
