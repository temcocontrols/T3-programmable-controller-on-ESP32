/* Reads the history settings the customer already has.
 *
 * The monitor table is T3000's own configuration, saved with the rest of the
 * device setup and edited in T3000 or on the panel.  Two bytes of each monitor
 * describe its history:
 *
 *   second_interval_time, minute_interval_time, hour_interval_time
 *       the sample interval
 *   max_time
 *       the length of the record: the high 2 bits pick the unit
 *       (01 = minutes, 10 = hours, 11 = days), the low 6 bits the count
 *
 * This file turns those bytes into seconds so a storage layer can size itself
 * from them, and reports what the existing flash ring can hold at that
 * interval.  Reading only: nothing is written back to the settings. */

#include <stdio.h>

#include "esp_log.h"

#include "ud_str.h"
#include "user_data.h"
#include "HUB_Module/hub_history_window.h"

static const char *TAG = "hub_hist";

/* The flash ring: 16 pages of 4 KB, 16 bytes per record (see flash.c). */
#define HIST_RING_RECORDS  4096u

static uint32_t monitor_interval_s(const Str_monitor_point *m)
{
    return (uint32_t)m->second_interval_time +
           (uint32_t)m->minute_interval_time * 60u +
           (uint32_t)m->hour_interval_time * 3600u;
}

/* max_time bit layout, as documented in ud_str.h. */
static uint32_t monitor_depth_s(uint8_t max_time)
{
    const uint8_t unit = (uint8_t)((max_time >> 6) & 0x03u);
    const uint32_t count = (uint32_t)(max_time & 0x3Fu);

    if (count == 0) {
        return 0;
    }
    switch (unit) {
        case 1:  return count * 60u;
        case 2:  return count * 3600u;
        case 3:  return count * 86400u;
        default: return count * 60u;   /* unit 0 has no meaning; read as minutes */
    }
}

bool hub_history_window_get(hub_history_window_t *out)
{
    if (out == NULL) {
        return false;
    }
    *out = (hub_history_window_t){0};

    for (int i = 0; i < MAX_MONITORS; i++) {
        const Str_monitor_point *m = &monitors[i];
        if (m->status == 0 || m->num_inputs == 0) {
            continue;                  /* monitor off, or nothing listed in it */
        }

        out->monitors_on++;
        out->points = (uint16_t)(out->points + m->num_inputs);

        const uint32_t interval = monitor_interval_s(m);
        if (interval != 0 && (out->interval_s == 0 || interval < out->interval_s)) {
            out->interval_s = (uint16_t)(interval > 0xFFFFu ? 0xFFFFu : interval);
        }

        const uint32_t depth = monitor_depth_s(m->max_time);
        if (depth > out->want_s) {
            out->want_s = depth;
        }
    }

    if (out->monitors_on == 0) {
        return true;
    }
    out->configured = true;

    /* Every logged point shares one ring, so one point gets
     * HIST_RING_RECORDS / points records. */
    if (out->points > 0 && out->points <= HIST_RING_RECORDS && out->interval_s > 0) {
        out->have_s = (HIST_RING_RECORDS / out->points) * out->interval_s;
    }
    return true;
}

void hub_history_window_note(void)
{
    hub_history_window_t w;

    if (!hub_history_window_get(&w) || !w.configured) {
        return;
    }

    const uint32_t want_h = w.want_s / 3600u;
    const uint32_t have_h = w.have_s / 3600u;

    ESP_LOGI(TAG, "%u monitor(s), %u point(s), every %u s",
             (unsigned)w.monitors_on, (unsigned)w.points, (unsigned)w.interval_s);

    if (w.want_s == 0) {
        /* interval 0 means sample on change: there is no time-based length */
        ESP_LOGI(TAG, "monitor records on change; flash ring holds %u record(s) per point",
                 (unsigned)(w.points ? HIST_RING_RECORDS / w.points : 0));
        return;
    }

    if (w.have_s >= w.want_s) {
        ESP_LOGI(TAG, "settings ask %u h, flash holds %u h", (unsigned)want_h, (unsigned)have_h);
    } else {
        ESP_LOGW(TAG, "settings ask %u h, flash holds %u h: %u h short",
                 (unsigned)want_h, (unsigned)have_h, (unsigned)(want_h - have_h));
    }
}
