/**
 * @file hub_senml.c
 * @brief SenML uplink - the topic and payload contract the CM5 server used.
 *
 * The CM5 ran a Python publisher that packed point values as SenML records and
 * sent them to channels/<channel>/messages/<site>/<lite>/<type>/<category>/
 * <hw_type>/<hw_id>. Portals subscribed to that shape. This module produces the
 * same shape from the hub's own point tables, so swapping the box does not
 * change what the customer's portal sees.
 *
 * Off by default. Nothing is published until hub_senml_configure() has been
 * given a site identity, because publishing under a guessed site id is worse
 * than publishing nothing.
 */

#include "hub_senml.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "Mqtt_Handler.h"
#include "hub_api.h"

static const char *TAG = "hub_senml";

#define SENML_TASK_STACK      6144
#define SENML_TASK_PRIO       3
#define SENML_JSON_CAP        8192
#define SENML_MAX_RECORDS     50
#define SENML_MIN_EPOCH       1600000000u
#define SENML_DEFAULT_PERIOD  60

static hub_senml_cfg_t s_cfg;
static bool            s_started;
static uint32_t        s_last_publish;

// The point walker lives in hub_api_bind.c, next to the tables it reads.
extern bool hub_api_bind_walk(hub_api_point_iter_t emit, void *ctx);

static uint32_t senml_now(void)
{
    time_t t = time(NULL);
    if ((uint32_t)t >= SENML_MIN_EPOCH) {
        return (uint32_t)t;
    }
    // No wall clock yet: uptime keeps the record well formed, Grafana is not the
    // consumer here, the portal only plots what it is given.
    return (uint32_t)(esp_timer_get_time() / 1000000ULL);
}

static void senml_alias(const char *in, char *out, size_t out_len)
{
    size_t i = 0;
    if (out_len == 0) {
        return;
    }
    if (in == NULL) {
        in = "unknown";
    }
    for (; in[i] != '\0' && (i + 1) < out_len; i++) {
        out[i] = (in[i] == ' ') ? '_' : in[i];
    }
    out[i] = '\0';
}

static const char *senml_cpu_id(char *buf, size_t len)
{
    if (s_cfg.gwid_site != 0) {
        snprintf(buf, len, "%u", (unsigned)s_cfg.gwid_site);
    } else {
        snprintf(buf, len, "%016llu", (unsigned long long)s_cfg.gwid_lite);
    }
    return buf;
}

static const char *senml_base_name(char *buf, size_t len)
{
    const char *site = (s_cfg.site_id[0] != '\0') ? s_cfg.site_id : "TEST_SITE";
    snprintf(buf, len, "%s:%016llu:", site, (unsigned long long)s_cfg.gwid_lite);
    return buf;
}

// channels/<channel>/messages/<site>/<lite>/<data_type>/<category>/<hw_type>/<hw_id>
static void senml_topic(char *buf, size_t len, const char *data_type)
{
    char cpu[24];
    senml_cpu_id(cpu, sizeof(cpu));
    snprintf(buf, len,
             "channels/%u/messages/%u/%016llu/%s/general/gateway/%s",
             (unsigned)s_cfg.channel_id,
             (unsigned)s_cfg.gwid_site,
             (unsigned long long)s_cfg.gwid_lite,
             data_type,
             cpu);
}

static bool senml_send(const char *topic, cJSON *root)
{
    char *text = cJSON_PrintUnformatted(root);
    bool ok = false;
    if (text == NULL) {
        ESP_LOGW(TAG, "payload too large to serialise");
        return false;
    }
    if (strlen(text) >= SENML_JSON_CAP) {
        ESP_LOGW(TAG, "payload %u bytes over cap, dropped", (unsigned)strlen(text));
    } else {
        int rc = Mqtt_Handler_Publish(topic, text, 1, false);
        if (rc < 0) {
            ESP_LOGW(TAG, "publish to %s rejected (broker down?)", topic);
        } else {
            ok = true;
        }
    }
    cJSON_free(text);
    return ok;
}

typedef struct {
    cJSON *array;
    uint32_t now;
    int count;
} senml_ctx_t;

static bool senml_emit(void *ctx, const hub_api_point_t *pt)
{
    senml_ctx_t *c = (senml_ctx_t *)ctx;
    char alias[64];
    cJSON *rec;
    cJSON *item;

    if (c == NULL || pt == NULL || !pt->valid) {
        return true;
    }
    if (c->count >= SENML_MAX_RECORDS) {
        return false;
    }

    senml_alias(pt->point_id ? pt->point_id : pt->name, alias, sizeof(alias));
    rec = cJSON_CreateObject();
    if (rec == NULL) {
        return false;
    }
    cJSON_AddStringToObject(rec, "n", alias);
    cJSON_AddNumberToObject(rec, "ut", (double)(pt->ts ? pt->ts : c->now));
    if (pt->unit != NULL && pt->unit[0] != '\0') {
        cJSON_AddStringToObject(rec, "u", pt->unit);
    }
    item = cJSON_AddNumberToObject(rec, "v", (double)pt->value);
    if (item == NULL) {
        cJSON_Delete(rec);
        return false;
    }
    cJSON_AddItemToArray(c->array, rec);
    c->count++;
    return true;
}

// One asset batch: base name record, gateway serial, then every live point.
static bool senml_publish_asset(void)
{
    char topic[160];
    char bn[64];
    char cpu[24];
    cJSON *root = cJSON_CreateArray();
    cJSON *rec;
    senml_ctx_t ctx;
    bool ok;

    if (root == NULL) {
        return false;
    }

    rec = cJSON_CreateObject();
    if (rec != NULL) {
        cJSON_AddStringToObject(rec, "bn", senml_base_name(bn, sizeof(bn)));
        cJSON_AddStringToObject(rec, "n", "GW_CPU_Serial");
        cJSON_AddStringToObject(rec, "vs", senml_cpu_id(cpu, sizeof(cpu)));
        cJSON_AddItemToArray(root, rec);
    }

    ctx.array = root;
    ctx.now = senml_now();
    ctx.count = 0;
    hub_api_bind_walk(senml_emit, &ctx);

    senml_topic(topic, sizeof(topic), "asset");
    ok = senml_send(topic, root);
    cJSON_Delete(root);
    return ok;
}

// Heartbeat batch: the portal uses this to mark a site as alive.
static bool senml_publish_heartbeat(void)
{
    char topic[160];
    char bn[64];
    char cpu[24];
    cJSON *root = cJSON_CreateArray();
    cJSON *rec;
    uint32_t now = senml_now();
    bool ok;

    if (root == NULL) {
        return false;
    }

    rec = cJSON_CreateObject();
    if (rec != NULL) {
        cJSON_AddStringToObject(rec, "bn", senml_base_name(bn, sizeof(bn)));
        cJSON_AddStringToObject(rec, "n", "GW_CPU_Serial_ID");
        cJSON_AddStringToObject(rec, "vs", senml_cpu_id(cpu, sizeof(cpu)));
        cJSON_AddItemToArray(root, rec);
    }

    rec = cJSON_CreateObject();
    if (rec != NULL) {
        cJSON_AddStringToObject(rec, "n", "Status");
        cJSON_AddNumberToObject(rec, "ut", (double)now);
        cJSON_AddStringToObject(rec, "vs", "Alive");
        cJSON_AddItemToArray(root, rec);
    }

    rec = cJSON_CreateObject();
    if (rec != NULL) {
        cJSON_AddStringToObject(rec, "n", "SiteId");
        cJSON_AddNumberToObject(rec, "ut", (double)now);
        cJSON_AddStringToObject(rec, "vs",
                                (s_cfg.site_id[0] != '\0') ? s_cfg.site_id : "TEST_SITE");
        cJSON_AddItemToArray(root, rec);
    }

    senml_topic(topic, sizeof(topic), "heartbeat");
    ok = senml_send(topic, root);
    cJSON_Delete(root);
    return ok;
}

esp_err_t hub_senml_publish_once(void)
{
    if (s_cfg.gwid_lite == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    bool asset = senml_publish_asset();
    bool beat = senml_publish_heartbeat();
    if (asset || beat) {
        s_last_publish = senml_now();
        return ESP_OK;
    }
    return ESP_FAIL;
}

uint32_t hub_senml_last_publish(void)
{
    return s_last_publish;
}

static void senml_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t period = s_cfg.interval_s ? s_cfg.interval_s : SENML_DEFAULT_PERIOD;
        hub_senml_publish_once();
        vTaskDelay(pdMS_TO_TICKS(period * 1000));
    }
}

esp_err_t hub_senml_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    if (s_cfg.gwid_lite == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(senml_task, "hub_senml", SENML_TASK_STACK, NULL,
                    SENML_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "task create failed");
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    ESP_LOGI(TAG, "SenML uplink on channel %u, site %u, period %us",
             (unsigned)s_cfg.channel_id, (unsigned)s_cfg.gwid_site,
             (unsigned)(s_cfg.interval_s ? s_cfg.interval_s : SENML_DEFAULT_PERIOD));
    return ESP_OK;
}

esp_err_t hub_senml_configure(const hub_senml_cfg_t *cfg)
{
    if (cfg == NULL || cfg->gwid_lite == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    s_cfg.site_id[sizeof(s_cfg.site_id) - 1] = '\0';
    return hub_senml_start();
}
