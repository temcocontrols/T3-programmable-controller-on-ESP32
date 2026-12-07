# Integration - all PLC branches in one image

Branch: `plc/integration`, cut from `maurice` (f0d6578).
Purpose: prove the eighteen `plc/*` branches compose into one firmware, and be
the candidate image for a site that wants to run without the CM5.

## Result

`cmake` configure and `ninja all` exit 0. `temco_app.bin` 3,511,568 bytes.
Zero errors. Warnings in the merged files are the ones that predate this work
(`flash.c` lines 186 and 2128-2130, `kind_is_analog` in `hub_api_bind.c`).

Every merged feature is in the linked image, checked with `nm` on the elf:

```
T hub_api_tls_start
T hub_history_window_note
T hub_snmp_trap_start
T read_trendlog_bytes
T trendlog_pages_for_range
T ui_json_chart_note
```

## Merge order

Chosen so each branch lands after the ones it depends on, and so the two
branches that rewrite the trendlog land last where the conflicts are visible.

| # | Branch | Commit | Note |
| --- | --- | --- | --- |
| 1 | `plc/feature-map` | ee2f927 | docs |
| 2 | `plc/point-model` | d38bb26 | point checker |
| 3 | `plc/trendlog-lock` | 75953e2 | write lock |
| 4 | `plc/trendlog-buffer` | 461b035 | caller buffer read |
| 5 | `plc/hub-status` | b8f6fdb | /status, firmware revision |
| 6 | `plc/api-attach` | 973a77e | API on the port 80 server |
| 7 | `plc/rest-points` | 2c1dc43 | /api/v1/points |
| 8 | `plc/hub-screens` | 3948a99 | status screen |
| 9 | `plc/screen-points` | 662c150 | `pt_<id>` live labels |
| 10 | `plc/screens-plc-ui` | 21ab494 | PLC home and energy screens |
| 11 | `plc/energy-chart` | aa2f86b | chart widget |
| 12 | `plc/snmp-trap` | 1924add | trap receiver on 162 |
| 13 | `plc/wireguard-status` | efabf04 | registers 2210 and 2211 |
| 14 | `plc/api-tls` | c3f8c29 | HTTPS on 443 |
| 15 | `plc/history-window` | 75e754e | retention note at boot |
| 16 | `plc/grafana-dashboard` | 9c92150 | dashboard JSON |
| 17 | `plc/trendlog-depth` | 5c61c37 | 4 MB ring |

`plc/fw-rev` is not merged: its content is no longer in the tree, and the
firmware revision was re-landed by `plc/hub-status` as `main/fw_rev.c`.

## Conflicts and how they were resolved

Four merges conflicted. None needed a design change; each was two independent
edits to the same lines.

**`plc/hub-status` + `plc/api-attach`, `main/wifi_web_server.c`.** Both add a
handler registration at the end of server start. Kept both: `/status` first,
then `hub_api_attach(server)`. One server, so `/status`, `/metrics`, `/api/v1/*`
and the config page share port 80.

**`plc/api-tls` + `plc/snmp-trap`, `main/HUB_Module/hub_module.c`.** Each adds an
include and a start call. Kept both: traps start, then TLS. Boot order matters
only in that both must be after `hub_api_bind()`, which they are.

**`plc/history-window`, `hub_module.c` and `main/CMakeLists.txt`.** Same shape:
keep `hub_history_window_note()` (before the network services, one log line),
keep the trap and TLS starts, keep both sources in CMake.

**`plc/trendlog-depth` against `trendlog-lock` and `trendlog-buffer`.** This was
the real one. Three files, four regions:

- `flash.c` save path: keep the write lock (from `trendlog-lock`) *and* the
  runtime page and address (from `trendlog-depth`). The lock is taken before the
  page is computed, so a page cannot be erased under a reader.
- `flash.c` read path: `read_trendlog_bytes()` now resolves the partition and
  uses `s_tlog_base` + `page * TRENDLOG_PAGE_SIZE` instead of the fixed
  `TRENDLOG_ADDR`. `read_trendlog()` stays as a wrapper that passes the shared
  buffer, so the bacnet path is untouched.
- `flash.h`: both declaration blocks, appended.
- `hub_api_bind.c`: the range loop reads each segment into its own `seg_buf`
  (from `trendlog-buffer`) from `pages[pi]` (from `trendlog-depth`), inside the
  mutex (from `trendlog-depth`).

The combination is strictly better than either branch alone: the depth branch
gained the caller-owned buffer, and the buffer branch gained the deep ring.

## What this image contains

Modbus, BACnet and T3000 on the same point tables; `/api/v1/*` and `/metrics` on
80, the same handlers on 443; SNMP trap receive on 162; WireGuard state in
registers 2210 and 2211; the PLC home and energy screens with live labels and a
trend chart; 4 MB of trendlog behind `/api/v1/query_range`; a status screen and
`/status`; a boot line stating requested retention against what the ring holds.

## What it still does not do

These are decisions, not code:

1. SenML uplink has a publisher and no site identity. Something must supply
   channel, site id and gateway id per site.
2. No InfluxQL on 8086. Grafana works through the Prometheus datasource; a site
   keeping its Influx panels needs the shim, and that waits on whether the site
   keeps those panels.
3. No write path. Their GraphQL writes registers; the hub API is read-only on
   purpose. Whether a site may write through HTTP is a security decision.
4. Vendor portal replacement does not exist.

## Flash

This image needs the partition table, so it is a full flash, not an app-only
update: the 4 MB trendlog partition appears only when the table is written. An
app-only update boots and keeps the legacy 16-page history.

## Next step

Bench bring-up on a real board. No `plc/*` branch has ever run on hardware, and
this one is the first that has all of them at once.

## Addendum: three later branches on top

`plc/integration` was fast-forwarded to `c4d1580`, which adds three branches in
a chain. The image builds the same way and is 3,526,624 bytes.

| Branch | Commit | What it changes |
| --- | --- | --- |
| `plc/query-range-group` | 9cd5560 | `query_range` returns one series per point, not one per record |
| `plc/site-page` | 3a6cacf | `/hub` dashboard served from the image |
| `plc/bench-bringup` | c4d1580 | `Documents/Bench/hub_bringup.ps1` and its mock |

The first is a correctness fix without which Grafana plots a single dot. The
second is what a site looks at once the CM5 is gone. The third is how the two
get proven on a board.

