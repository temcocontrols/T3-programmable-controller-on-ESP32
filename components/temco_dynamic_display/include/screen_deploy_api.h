#pragma once

#include <stdbool.h>
#include "esp_http_server.h"

/* Status reported by an optional device-side (JSON) renderer. */
typedef struct {
    bool ui_json;       /* JSON UI is driving the display */
    bool build_ok;
    bool forced_compiled; /* runtime switch: JSON renderer disabled by request */
    char mode[10];      /* "auto" | "json" | "compiled" */
    bool mode_failed;   /* JSON was wanted but could not be served */
    char screen[64];    /* current screen name */
    char last_error[96];
} screen_ui_status_t;

typedef void (*screen_ui_status_fn)(screen_ui_status_t *out);
/* Called after a successful commit; returns true when a UI reload was queued. */
typedef bool (*screen_ui_apply_fn)(const char *slot, int revision);

/* Explicit UI mode switch (GET+POST /api/eez-device/ui-mode).
 *   mode 0 = json, 1 = compiled, 2 = auto (compiled until something is deployed)
 * Returns 1 when the compiled UI ends up in use, 0 for the JSON UI. Either hook
 * may be NULL. */
typedef int (*screen_ui_set_mode_fn)(int mode);

/* Queue navigation to a design screen; returns false when unavailable. */
typedef bool (*screen_ui_goto_fn)(const char *screen_name);

/* Drop one cached screen and rebuild it if it is on screen. NULL name = full reload. */
typedef void (*screen_ui_invalidate_fn)(const char *name);

/* Enable/disable the renderer's geometry dump (POST /api/eez-device/ui-debug).
 * enable < 0 only reports the current state.  Returns 1 when enabled. */
typedef int (*screen_ui_debug_fn)(int enable);

/* Registers the renderer hooks (all may be NULL to report "compiled"). */
void screen_deploy_set_ui_hooks(screen_ui_status_fn status_fn, screen_ui_apply_fn apply_fn);
void screen_deploy_set_ui_mode_hook(screen_ui_set_mode_fn set_mode_fn);
void screen_deploy_set_ui_goto_hook(screen_ui_goto_fn goto_fn);
void screen_deploy_set_ui_debug_hook(screen_ui_debug_fn debug_fn);
void screen_deploy_set_ui_invalidate_hook(screen_ui_invalidate_fn invalidate_fn);

/* Drop decoded hub images and rebuild the current JSON screen. */
typedef void (*screen_ui_images_fn)(void);
void screen_deploy_set_ui_images_hook(screen_ui_images_fn images_fn);

/* Tell the renderer the stored screen set changed outside a deploy transaction
 * (factory reset): it re-evaluates the mode and reloads the UI. */
void screen_deploy_notify_applied(void);

/* REST PUT/PATCH of a single screen: rebuild that screen only. */
void screen_deploy_notify_screen(const char *name);

/* REST image push/delete: drop cached pixels and rebuild the current screen. */
void screen_deploy_notify_images(void);

/* Registers the deploy-transaction, capacity and status endpoints.
 * Called once from dynamic_display_task() after the legacy routes. */
esp_err_t screen_deploy_register_handlers(httpd_handle_t server);
