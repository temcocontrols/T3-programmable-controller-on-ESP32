# SNMP trap receive - why the hub needed an ear

Revision: 1. Date: 2026-12-07. Branch: `plc/snmp-trap`, cut from `maurice`.

## The gap, in one paragraph

The CM5 ran two SNMP processes. `snmpd` answered walks, and `trap_receiver` listened on
UDP 162 for traps that field devices sent on their own schedule. The Hub firmware has
always been able to send a trap and has never been able to hear one: `hub_snmp.c`
registers MIBs and raises `coldStart` at boot. So at a site where a controller raises
an alarm between two polls, the CM5 logged it and the hub does not. This is D3 in
`HUB-CM5-PARITY-Rev1.md`, and it is the cheapest of the seven deltas: one socket, one
decoder, no new dependency.

## What this branch adds

- `main/HUB_Module/hub_snmp_trap.c` and `.h`
- one line in `main/CMakeLists.txt`
- one call in `hub_module_init()`, after `hub_api_bind()`
- this page

The module owns the socket and the decode and nothing else. It does not subscribe to
anything, does not write to the point model, and does not decide what a trap means.
Two hooks carry that decision, so later work does not edit this file:

| hook | signature | used for |
|---|---|---|
| resolver | `bool (*)(const char *oid, char *point, int len)` | map an oid onto a point id in the live model |
| sink | `void (*)(const hub_snmp_trap_record_t *)` | alarm ledger, MQTT publish, email |

With neither hook installed the module still decodes and logs every trap. That is the
state on this branch, and it is enough to prove a device can reach the hub.

## What it accepts

- SNMPv1 trap (`0xA4`) and SNMPv2c trap (`0xA7`) on UDP 162.
- Definite-length BER only. Indefinite length is not legal in SNMP and is refused.
- Up to 16 varbinds per trap. A longer trap is decoded up to the sixteenth and the rest
  is dropped, with the count in the log line.
- Values decoded: INTEGER, OCTET STRING, OID, IpAddress, Counter32, Gauge32, TimeTicks,
  Counter64, NULL. Anything else is recorded with its tag and a zero value.

A datagram that is not a trap is counted as `dropped` and logged with its size and
source port, so a wrong community string or a scanner on the LAN is visible rather than
silent.

## What it does not do, on purpose

- No notification table, no filter tree, no MIB compiler. There is no INFORM or
  GETBULK handling; the CM5 did not need them either.
- No SNMPv3. The CM5 ran v2c and the field devices we have seen speak v1 or v2c.
- No write path. The trap record is read-only and never touches an output.

## Bench test

1. Flash the board, watch the log for `hub_snmp_trap: listening on UDP 162`.
2. From a PC on the same LAN, send a v2c trap:

```
snmptrap -v2c -c public 192.168.0.194:162 '' 1.3.6.1.4.1.64991.30.1.0 i 1
```

3. The board log must show `trap v2 from <pc-ip>:<port>` and the varbind line.
4. Send a v1 trap and repeat. `snmptrap -v1` takes enterprise, agent, generic, specific and
   uptime.
5. Send a non-SNMP datagram with `nc -u` and confirm `dropped` increments and nothing
   crashes.

The socket is opened at init, so the test does not need a network manager state, Wi-Fi
or LTE. On a wired bench the W5500 address answers on 162.

## Why the socket opens at boot and not on first use

A trap can arrive before anyone opens a page, and dropping the first alarm of the day is
the failure we are removing. A failed bind returns an error that is logged and does not
stop `hub_module_init()`, because a hub that cannot hear traps must still serve Modbus,
the API and the screens.
