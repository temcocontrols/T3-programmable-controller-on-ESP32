#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#define SCREEN_TXN_PARTITION "screen_data"

typedef enum {
    SCREEN_TXN_OK = 0,
    SCREEN_TXN_E_ARG,
    SCREEN_TXN_E_NO_TXN,
    SCREEN_TXN_E_BAD_JSON,
    SCREEN_TXN_E_TOO_LARGE,
    SCREEN_TXN_E_NO_SPACE,
    SCREEN_TXN_E_IO,
    SCREEN_TXN_E_CORRUPT,
} screen_txn_error_t;

typedef struct {
    size_t total;
    size_t used;
    size_t free;
    size_t slot_free;
    size_t reserved;
    size_t max_file;
    char active_slot;
    int revision;
} screen_txn_capacity_t;

/* active slot / revision, valid after screen_txn_init() */
const char *screen_txn_active_slot(void);
int screen_txn_revision(void);
bool screen_txn_is_ready(void);

/* True when `json` is an object with a widgets object. Empty widgets is a
 * blank screen. Direct PUT/PATCH use the same rule as deploy staging. */
bool screen_txn_is_renderable_screen_json(const char *json, size_t len);

/* REST PUT/PATCH writes the active slot in place.  Bump revision 0 → 1 so the
 * next boot does not treat those files as factory JSON and overwrite them. */
esp_err_t screen_txn_note_customized(void);
/* Same operation, for callers already holding the store lock. */
esp_err_t screen_txn_note_customized_locked(void);

/* start screen of the last successful commit ("" when unset) */
const char *screen_txn_start_screen(void);

/* screen/image counts of the last successful commit */
void screen_txn_last_counts(int *screens, int *images);

/* reads <area>/<name>.json from the active slot; buffer is malloc'd and owned
 * by the caller */
esp_err_t screen_txn_read_active(const char *area, const char *name,
                                 char **out_buf, size_t *out_len);

/* names (without .json) of every file of `area` in the active slot */
esp_err_t screen_txn_list_active(const char *area, char names[][64],
                                 size_t max_count, size_t *out_count);

/* path of a file inside the active slot: /spiffs/<A|B>/<area>/<name>.json */
void screen_slot_path(const char *area, const char *name, char *buf, size_t n);
esp_err_t screen_txn_init(void);
esp_err_t screen_txn_capacity(screen_txn_capacity_t *out);

/* Cheap partition usage (esp_spiffs_info only): safe to call on every status
 * poll.  screen_txn_capacity() additionally walks the inactive slot to report
 * slot_free/reserved, which costs ~0.8 s on this flash. */
void screen_txn_usage(size_t *total, size_t *used, size_t *free_bytes);

esp_err_t screen_txn_begin(const char *deploy_id, int revision, const char *start_screen);
esp_err_t screen_txn_stage(const char *deploy_id, const char *area, const char *name,
                           const char *data, size_t len, char *sha_out, size_t sha_len,
                           screen_txn_error_t *err_code);
esp_err_t screen_txn_commit(const char *deploy_id, int *revision_out,
                            char *problems, size_t problems_len);
/* ESP_OK clears the open deploy. ESP_ERR_NOT_FOUND means nothing is open.
 * ESP_ERR_INVALID_STATE means a different deploy is open and was left alone. */
esp_err_t screen_txn_abort(const char *deploy_id);

/* Id of the deploy that is open now, or ESP_ERR_NOT_FOUND. */
esp_err_t screen_txn_open_id(char *out, size_t out_len);

/* JSON description of the open deploy, or ESP_ERR_NOT_FOUND. Caller frees *out. */
esp_err_t screen_txn_status_json(const char *deploy_id, char **out);

/* Called with the store locked after its partition has been formatted. */
esp_err_t screen_txn_reset_to_seed(void);
