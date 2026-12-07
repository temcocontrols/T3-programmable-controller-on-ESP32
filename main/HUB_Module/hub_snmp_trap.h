/**
 * @file hub_snmp_trap.h
 * @brief SNMP trap receive for the Hub.
 *
 * The CM5 ran snmpd as an agent and trap_receiver as a second process. Field
 * devices raised traps at the CM5 and it turned them into alarms. The hub has
 * always been able to send a coldStart trap and has never been able to hear one.
 *
 * This module is the ear: one UDP socket on 162, an SNMPv1/v2c decode, and a
 * fixed-size record handed to a sink. It owns no policy. There are no
 * subscriptions, no notification tables and no MIB compiler in the tree, so a
 * trap arrives with no declared meaning beyond its own varbinds. The two hooks
 * below are how meaning is attached without editing this file:
 *
 *   - resolver: map an object identifier onto a point in the live point model
 *   - sink:     take the finished record, for logging, MQTT or the alarm ledger
 *
 * Both are optional. With no resolver and no sink the module still decodes and
 * logs every trap, which is what a bench check needs.
 */

#ifndef HUB_SNMP_TRAP_H
#define HUB_SNMP_TRAP_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HUB_SNMP_TRAP_MAX_VARBINDS 16
#define HUB_SNMP_TRAP_OID_LEN      96
#define HUB_SNMP_TRAP_TEXT_LEN     48

/* One varbind, already decoded. Numbers are widened to int32 so a counter and
 * an integer can share the field; text is the printable form of an octet string
 * or an object identifier value. */
typedef struct {
    char    oid[HUB_SNMP_TRAP_OID_LEN];   /* dotted, no leading dot */
    uint8_t type;                         /* ASN.1 tag as received */
    int32_t value;
    char    text[HUB_SNMP_TRAP_TEXT_LEN];
} hub_snmp_trap_varbind_t;

typedef struct {
    uint8_t  version;                     /* 0 = v1, 1 = v2c */
    uint8_t  pdu_type;                    /* 0xA7 trap v2, 0xA4 trap v1 */
    uint32_t source_ip;                   /* network order, as from recvfrom */
    uint16_t source_port;
    char     community[32];
    uint8_t  generic_type;                /* v1 only */
    uint8_t  specific_type;               /* v1 only */
    uint32_t uptime_ticks;                /* v1 time-stamp */
    int      varbind_count;
    hub_snmp_trap_varbind_t varbinds[HUB_SNMP_TRAP_MAX_VARBINDS];
} hub_snmp_trap_record_t;

typedef struct {
    uint32_t received;                    /* datagrams read from the socket */
    uint32_t parsed;                      /* datagrams that decoded */
    uint32_t dropped;                     /* malformed or truncated */
    uint32_t last_source_ip;              /* network order */
    uint32_t last_at;                     /* unix seconds, 0 if never */
    char     last_oid[HUB_SNMP_TRAP_OID_LEN];
    int32_t  last_value;
} hub_snmp_trap_stats_t;

/* Resolve a trap object identifier to a point id in the live model.
 * Return true and write the id when the oid belongs to a point. */
typedef bool (*hub_snmp_trap_resolver_t)(const char *oid, char *point_id, int point_id_len);

/* Take a finished record. Called from the receive task, so keep it short and
 * do not block. */
typedef void (*hub_snmp_trap_sink_t)(const hub_snmp_trap_record_t *record);

esp_err_t hub_snmp_trap_start(void);
esp_err_t hub_snmp_trap_stop(void);
bool      hub_snmp_trap_is_running(void);
void      hub_snmp_trap_get_stats(hub_snmp_trap_stats_t *out);

void hub_snmp_trap_set_resolver(hub_snmp_trap_resolver_t resolver);
void hub_snmp_trap_set_sink(hub_snmp_trap_sink_t sink);

/* Decode one datagram. Exposed so a bench test can feed captured bytes without
 * a socket. Returns the varbind count, or -1 when the buffer is not an SNMP
 * trap. */
int hub_snmp_trap_parse(const uint8_t *buf, int len,
                        hub_snmp_trap_record_t *record,
                        uint32_t source_ip, uint16_t source_port);

#ifdef __cplusplus
}
#endif

#endif /* HUB_SNMP_TRAP_H */
