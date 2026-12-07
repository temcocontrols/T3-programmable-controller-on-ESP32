/**
 * @file hub_snmp_trap.c
 * @brief SNMP trap receive: UDP 162, SNMPv1 and SNMPv2c decode, log and sink.
 *
 * Why this exists: the CM5 ran a trap receiver and turned field alarms into
 * notifications. On the hub, hub_snmp.c only sends. A site that expects an
 * alarm to appear when a downstream device raises one sees nothing after the
 * swap, and no amount of polling covers it, because a trap is the device
 * telling us something happened between two polls.
 *
 * Scope is deliberately small. This file owns the socket, the decode and the
 * record. It does not decide what a trap means, does not subscribe to
 * anything, and does not write to the point model. A resolver hook answers
 * "which point is this oid", a sink hook takes the finished record. With
 * neither installed it still logs, which is enough to prove a device can reach
 * us.
 */

#include "hub_snmp_trap.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

static const char *TAG = "hub_snmp_trap";

#define TRAP_PORT          162
#define TRAP_TASK_STACK    6144
#define TRAP_TASK_PRIO     4
#define TRAP_RCV_TIMEOUT_S 1

/* ASN.1 tags we decode. Anything else is skipped without failing the record. */
#define ASN_INTEGER        0x02
#define ASN_OCTET_STRING   0x04
#define ASN_NULL           0x05
#define ASN_OID            0x06
#define ASN_SEQUENCE       0x30
#define ASN_IPADDRESS      0x40
#define ASN_COUNTER32      0x41
#define ASN_GAUGE32        0x42
#define ASN_TIMETICKS      0x43
#define ASN_OPAQUE         0x44
#define ASN_COUNTER64      0x46
#define PDU_TRAP_V1        0xA4
#define PDU_TRAP_V2        0xA7

typedef struct {
    const uint8_t *p;
    int len;
    int pos;
} ber_t;

static int s_sock = -1;
static TaskHandle_t s_task;
static volatile bool s_running;
static hub_snmp_trap_stats_t s_stats;
static hub_snmp_trap_resolver_t s_resolver;
static hub_snmp_trap_sink_t s_sink;

static int ber_byte(ber_t *b)
{
    if (b->pos >= b->len) {
        return -1;
    }
    return b->p[b->pos++];
}

/* Definite lengths only. Indefinite form is not legal in SNMP and is refused
 * rather than guessed at. */
static int ber_len(ber_t *b)
{
    int c = ber_byte(b);
    if (c < 0) {
        return -1;
    }
    if ((c & 0x80) == 0) {
        return c;
    }
    int n = c & 0x7f;
    if ((n == 0) || (n > 4)) {
        return -1;
    }
    int v = 0;
    for (int i = 0; i < n; i++) {
        c = ber_byte(b);
        if (c < 0) {
            return -1;
        }
        v = (v << 8) | c;
    }
    return v;
}

/* Open a child view on the next element. */
static bool ber_open(ber_t *parent, uint8_t want_tag, ber_t *child)
{
    int t = ber_byte(parent);
    if ((t < 0) || ((uint8_t)t != want_tag)) {
        return false;
    }
    int l = ber_len(parent);
    if ((l < 0) || (parent->pos + l > parent->len)) {
        return false;
    }
    child->p = parent->p + parent->pos;
    child->len = l;
    child->pos = 0;
    parent->pos += l;
    return true;
}

static void berskip(ber_t *parent, uint8_t *tag_out)
{
    int t = ber_byte(parent);
    if (t < 0) {
        return;
    }
    int l = ber_len(parent);
    if ((l < 0) || (parent->pos + l > parent->len)) {
        return;
    }
    if (tag_out) {
        *tag_out = (uint8_t)t;
    }
    parent->pos += l;
}

static bool oid_to_text(const uint8_t *p, int len, char *out, int out_len)
{
    if ((len <= 0) || (out_len < 8)) {
        return false;
    }
    int used = 0;
    int first = p[0];
    int a = first / 40;
    int b = first % 40;
    if (a > 2) {
        a = 2;
        b = first - 80;
    }
    used = snprintf(out, out_len, "%d.%d", a, b);

    uint32_t v = 0;
    for (int i = 1; i < len; i++) {
        v = (v << 7) | (p[i] & 0x7f);
        if ((p[i] & 0x80) == 0) {
            if (used >= out_len - 2) {
                return false;
            }
            int w = snprintf(out + used, out_len - used, ".%lu", (unsigned long)v);
            if (w < 0 || used + w >= out_len) {
                return false;
            }
            used += w;
            v = 0;
        }
    }
    return true;
}

static int asn_signed(const uint8_t *p, int len)
{
    if (len <= 0) {
        return 0;
    }
    int32_t v;
    if (len >= 4) {
        v = (int32_t)(((uint32_t)p[len - 4] << 24) | ((uint32_t)p[len - 3] << 16) |
                      ((uint32_t)p[len - 2] << 8) | (uint32_t)p[len - 1]);
    } else {
        v = (p[0] & 0x80) ? -1 : 0;
        for (int i = 0; i < len; i++) {
            v = (v << 8) | p[i];
        }
    }
    return v;
}

static uint32_t asn_unsigned(const uint8_t *p, int len)
{
    uint32_t v = 0;
    int start = (len > 4) ? (len - 4) : 0;
    for (int i = start; i < len; i++) {
        v = (v << 8) | p[i];
    }
    return v;
}

static void copy_printable(const uint8_t *p, int len, char *out, int out_len)
{
    int n = 0;
    for (int i = 0; i < len && n < out_len - 1; i++) {
        uint8_t c = p[i];
        out[n++] = ((c >= 32) && (c < 127)) ? (char)c : '.';
    }
    out[n] = '\0';
}

static bool decode_varbind(ber_t *vb, hub_snmp_trap_varbind_t *out)
{
    ber_t oid;
    if (!ber_open(vb, ASN_OID, &oid)) {
        return false;
    }
    if (!oid_to_text(oid.p, oid.len, out->oid, sizeof(out->oid))) {
        return false;
    }

    int tag = ber_byte(vb);
    if (tag < 0) {
        return false;
    }
    int len = ber_len(vb);
    if ((len < 0) || (vb->pos + len > vb->len)) {
        return false;
    }
    const uint8_t *v = vb->p + vb->pos;
    out->type = (uint8_t)tag;
    out->value = 0;
    out->text[0] = '\0';

    switch ((uint8_t)tag) {
    case ASN_INTEGER:
        out->value = asn_signed(v, len);
        break;
    case ASN_COUNTER32:
    case ASN_GAUGE32:
    case ASN_TIMETICKS:
    case ASN_COUNTER64:
        out->value = (int32_t)asn_unsigned(v, len);
        break;
    case ASN_OCTET_STRING:
    case ASN_OPAQUE:
        copy_printable(v, len, out->text, sizeof(out->text));
        break;
    case ASN_OID:
        oid_to_text(v, len, out->text, sizeof(out->text));
        break;
    case ASN_IPADDRESS:
        if (len == 4) {
            snprintf(out->text, sizeof(out->text), "%u.%u.%u.%u",
                     (unsigned)v[0], (unsigned)v[1], (unsigned)v[2], (unsigned)v[3]);
        }
        break;
    case ASN_NULL:
    default:
        break;
    }
    vb->pos += len;
    return true;
}

int hub_snmp_trap_parse(const uint8_t *buf, int len,
                        hub_snmp_trap_record_t *record,
                        uint32_t source_ip, uint16_t source_port)
{
    if ((buf == NULL) || (record == NULL) || (len < 16)) {
        return -1;
    }

    memset(record, 0, sizeof(*record));
    record->source_ip = source_ip;
    record->source_port = source_port;

    ber_t b = { buf, len, 0 };
    ber_t msg;
    if (!ber_open(&b, ASN_SEQUENCE, &msg)) {
        return -1;
    }

    ber_t field;
    int32_t version = 0;
    if (ber_open(&msg, ASN_INTEGER, &field)) {
        version = asn_signed(field.p, field.len);
    } else {
        return -1;
    }
    record->version = (uint8_t)version;

    if (!ber_open(&msg, ASN_OCTET_STRING, &field)) {
        return -1;
    }
    int clen = field.len;
    if (clen > (int)sizeof(record->community) - 1) {
        clen = (int)sizeof(record->community) - 1;
    }
    memcpy(record->community, field.p, clen);

    int pdu_tag = ber_byte(&msg);
    if (pdu_tag < 0) {
        return -1;
    }
    record->pdu_type = (uint8_t)pdu_tag;
    if ((record->pdu_type != PDU_TRAP_V2) && (record->pdu_type != PDU_TRAP_V1)) {
        return -1;
    }
    int pdu_len = ber_len(&msg);
    if ((pdu_len < 0) || (msg.pos + pdu_len > msg.len)) {
        return -1;
    }
    ber_t pdu = { msg.p + msg.pos, pdu_len, 0 };

    if (record->pdu_type == PDU_TRAP_V2) {
        /* request-id, error-status, error-index */
        for (int i = 0; i < 3; i++) {
            uint8_t t = 0;
            berskip(&pdu, &t);
            if (t != ASN_INTEGER) {
                return -1;
            }
        }
    } else {
        uint8_t t = 0;
        berskip(&pdu, &t);
        if (t != ASN_OID) {
            return -1;
        }
        berskip(&pdu, &t);           /* agent-addr, IpAddress */
        if (t != ASN_IPADDRESS) {
            return -1;
        }
        ber_t v;
        if (!ber_open(&pdu, ASN_INTEGER, &v)) {
            return -1;
        }
        record->generic_type = (uint8_t)asn_signed(v.p, v.len);
        if (!ber_open(&pdu, ASN_INTEGER, &v)) {
            return -1;
        }
        record->specific_type = (uint8_t)asn_signed(v.p, v.len);
        if (!ber_open(&pdu, ASN_TIMETICKS, &v)) {
            return -1;
        }
        record->uptime_ticks = asn_unsigned(v.p, v.len);
    }

    ber_t list;
    if (!ber_open(&pdu, ASN_SEQUENCE, &list)) {
        record->varbind_count = 0;
        return 0;
    }

    int n = 0;
    while ((list.pos < list.len) && (n < HUB_SNMP_TRAP_MAX_VARBINDS)) {
        ber_t vb;
        if (!ber_open(&list, ASN_SEQUENCE, &vb)) {
            break;
        }
        hub_snmp_trap_varbind_t tmp;
        memset(&tmp, 0, sizeof(tmp));
        if (decode_varbind(&vb, &tmp)) {
            record->varbinds[n++] = tmp;
        }
    }
    record->varbind_count = n;
    return n;
}

static void log_record(const hub_snmp_trap_record_t *rec)
{
    uint32_t ip = rec->source_ip;
    char point[24];

    ESP_LOGW(TAG, "trap v%u from %u.%u.%u.%u:%u, community=%s, %d varbind(s)",
             (unsigned)(rec->version + 1),
             (unsigned)(ip & 0xFF), (unsigned)((ip >> 8) & 0xFF),
             (unsigned)((ip >> 16) & 0xFF), (unsigned)((ip >> 24) & 0xFF),
             (unsigned)rec->source_port,
             rec->community[0] ? rec->community : "-",
             rec->varbind_count);

    for (int i = 0; i < rec->varbind_count; i++) {
        const hub_snmp_trap_varbind_t *vb = &rec->varbinds[i];
        const char *value = vb->text[0] ? vb->text : "";
        point[0] = '\0';
        if ((s_resolver != NULL) && s_resolver(vb->oid, point, (int)sizeof(point))) {
            ESP_LOGW(TAG, "  oid=%s point=%s value=%ld%s%s", vb->oid, point, (long)vb->value,
                     value[0] ? " text=" : "", value);
        } else {
            ESP_LOGW(TAG, "  oid=%s value=%ld%s%s", vb->oid, (long)vb->value,
                     value[0] ? " text=" : "", value);
        }
    }
}

static void trap_task(void *arg)
{
    (void)arg;
    uint8_t buf[1500];

    while (s_running) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        memset(&from, 0, sizeof(from));

        int n = recvfrom(s_sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &from_len);
        if (n <= 0) {
            if (!s_running) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        s_stats.received++;

        hub_snmp_trap_record_t rec;
        int vb = hub_snmp_trap_parse(buf, n, &rec, from.sin_addr.s_addr, ntohs(from.sin_port));
        if (vb < 0) {
            s_stats.dropped++;
            ESP_LOGW(TAG, "dropped %d bytes from port %u: not a trap we decode", n,
                     (unsigned)ntohs(from.sin_port));
            continue;
        }

        s_stats.parsed++;
        s_stats.last_source_ip = rec.source_ip;
        s_stats.last_at = (uint32_t)time(NULL);
        if (rec.varbind_count > 0) {
            snprintf(s_stats.last_oid, sizeof(s_stats.last_oid), "%s", rec.varbinds[0].oid);
            s_stats.last_value = rec.varbinds[0].value;
        }

        log_record(&rec);

        if (s_sink != NULL) {
            s_sink(&rec);
        }
    }

    s_sock = -1;
    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t hub_snmp_trap_start(void)
{
    if (s_running) {
        return ESP_OK;
    }

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket: errno %d", errno);
        return ESP_FAIL;
    }

    struct timeval tv = { .tv_sec = TRAP_RCV_TIMEOUT_S, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(TRAP_PORT);

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ESP_LOGE(TAG, "bind 162: errno %d", errno);
        close(sock);
        return ESP_FAIL;
    }

    s_sock = sock;
    s_running = true;

    if (xTaskCreate(trap_task, "hub_snmp_trap", TRAP_TASK_STACK, NULL, TRAP_TASK_PRIO, &s_task) != pdPASS) {
        s_running = false;
        close(sock);
        s_sock = -1;
        ESP_LOGE(TAG, "task create failed");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "listening on UDP 162, v1 and v2c, resolver=%s sink=%s",
             s_resolver ? "yes" : "no", s_sink ? "yes" : "no");
    return ESP_OK;
}

esp_err_t hub_snmp_trap_stop(void)
{
    if (!s_running) {
        return ESP_OK;
    }
    s_running = false;

    if (s_sock >= 0) {
        close(s_sock);
        s_sock = -1;
    }
    /* The task exits on the next recvfrom timeout. */
    for (int i = 0; (i < 300) && (s_task != NULL); i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return ESP_OK;
}

bool hub_snmp_trap_is_running(void)
{
    return s_running;
}

void hub_snmp_trap_get_stats(hub_snmp_trap_stats_t *out)
{
    if (out != NULL) {
        *out = s_stats;
    }
}

void hub_snmp_trap_set_resolver(hub_snmp_trap_resolver_t resolver)
{
    s_resolver = resolver;
}

void hub_snmp_trap_set_sink(hub_snmp_trap_sink_t sink)
{
    s_sink = sink;
}
