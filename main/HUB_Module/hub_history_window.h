#pragma once

/* History depth as the T3000 settings define it, and what the flash ring holds.
 *
 * The T3000 monitor table (monitors[MAX_MONITORS]) already carries the sample
 * interval and the length of history for each trendlog.  That table is the one
 * setting a customer edits, in T3000 or on the panel, and this file reads it.
 * There is deliberately no second setting: no NVS key, no web field, no default
 * that could disagree with the one the customer set.
 *
 * A storage layer sizes itself from these numbers.  Nothing here writes. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     configured;     /* at least one monitor is on        */
    uint8_t  monitors_on;    /* number of monitors with status on */
    uint16_t points;         /* points those monitors log         */
    uint16_t interval_s;     /* finest sample interval, seconds   */
    uint32_t want_s;         /* longest history requested, seconds*/
    uint32_t have_s;         /* window the flash ring gives one point, seconds */
} hub_history_window_t;

/* Fill `out` from the monitor table.  Returns false on a null argument; a device
 * with every monitor off still returns true with configured = false. */
bool hub_history_window_get(hub_history_window_t *out);

/* One log line at boot: what the settings ask for, what flash can hold, and the
 * gap in hours.  Silence on a device with no monitor on. */
void hub_history_window_note(void);

#ifdef __cplusplus
}
#endif
