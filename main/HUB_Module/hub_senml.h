#pragma once

// SenML uplink - the cloud contract the CM5 server used to speak.
//
// The CM5 published SenML batches to
//   channels/<channel>/messages/<site>/<lite>/<data_type>/<category>/<hw_type>/<hw_id>
// and the customer portal read them off the broker. The hub has to publish the
// same topic shape with the same record fields or a site that keeps its portal
// goes dark when the box is swapped.
//
// Everything here is opt-in: with no configuration the task does not start and
// nothing is published. Site identity is not guessed from a MAC address.

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t channel_id;    // pubChannelID
    uint32_t gwid_site;     // gwIDSite, 0 means "not enrolled", CPU id becomes the lite id
    uint64_t gwid_lite;     // processor id, printed zero padded to 16 digits
    char     site_id[34];   // site.json site_id, empty means TEST_SITE
    uint16_t interval_s;    // publish period, 0 falls back to 60
} hub_senml_cfg_t;

// Copy the configuration in and start the publish task. Repeating the call
// updates the configuration of the running task.
esp_err_t hub_senml_configure(const hub_senml_cfg_t *cfg);

// Start the task if a configuration has been supplied. Safe to call more than
// once. Returns ESP_ERR_INVALID_STATE when not configured.
esp_err_t hub_senml_start(void);

// Build and publish one asset batch and one heartbeat batch now. Used by the
// bench test, and by the task on every tick.
esp_err_t hub_senml_publish_once(void);

// Unix seconds of the last successful publish, 0 if never.
uint32_t hub_senml_last_publish(void);

#ifdef __cplusplus
}
#endif
