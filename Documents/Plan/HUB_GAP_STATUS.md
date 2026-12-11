# HUB2 gap status, 2026-12-11

Scope: the open rows in Postgres for this project (`PLC-PIE` plus the ungrouped
`BFnn` hub rows), and what the firmware actually contains today.

## 1. One branch now carries every PLC feature branch

`plc/hub2-integration` was built from `plc/hub2-led-ship` and merged, in order:
`plc/integration`, then `plc/hw-dashboard`.

These branches are now ancestors of `plc/hub2-integration`:

- api-attach, api-tls, bench-bringup, energy-chart, feature-map, fw-rev,
  grafana-dashboard, history-window, hub-eth-web, hub-screens, hub-status,
  hub2-led-ship, hw-dashboard, integration, point-model, query-range-group,
  rest-points, screen-points, screens-plc-ui, site-page, snmp-trap,
  trendlog-16m, trendlog-buffer, trendlog-depth, trendlog-lock,
  wireguard-status, maurice (SenML uplink)

Conflicts were only three files: `main/CMakeLists.txt` (embedded files list),
`main/webui/site.html` (two near-identical copies of the same page) and
`main/wifi_web_server.c` (two owners of `/hub`, and two handler-slot budgets).

Resolution taken:

- One `/hub` handler, the five-page UI from `plc/hub2-led-ship`. The site
  dashboard moved to `/site`, where it already was.
- Handler budget raised to 24 so the 15 pages and endpoints plus the five or six
  `hub_api` routes fit on one server.
- Embedded files: `webui/site.html`, `webui/hub.html`, `HUB_Module/api_cert.pem`,
  `HUB_Module/api_key.pem`.

## 2. What the merged image contains

| Row | Feature | Where it lives |
|-----|---------|----------------|
| BF100 | Site dashboard at `/hub`, five pages | `main/webui/hub.html`, `hub_get_handler` |
| BF105 | Hardware dashboard, KPI plus trend plus signal path | `hub.html` DASHBOARD page |
| BF97 | Energy chart from stored trendlog | `plc/energy-chart` |
| BF96 | PLC Group operator pages as JSON screens | `DefaultScreens/plc_energy_screen.json` |
| BF98/BF102 | Trendlog ring, 4 MB then 16 MB | `plc/trendlog-depth`, `plc/trendlog-16m` |
| — | microSD trend store, 30 s samples, history API | `main/sd_store.c`, `/api/history` |
| BF54 | Prometheus `/metrics`, `query_range`, labels, series | `main/HUB_Module/hub_api*.c` |
| BF59 | SNMP trap receive on UDP 162 to alarms | `plc/snmp-trap` |
| BF93 | TLS, certificate store, HTTPS on 443 | `plc/api-tls`, `api_cert.pem` |
| BF94 | WireGuard state on registers 2209 to 2211 | `plc/wireguard-status` |
| BF46 | Firmware revision and build string | `main/fw_rev.c`, `/status` |
| BF103 | Web server on a wired hub, no Wi-Fi event needed | boot start plus `wifi_web_server_watch_ethernet` |
| BF40 | REST contract under `/api` | `/api/hub`, `/api/data`, `/api/alarm`, `/api/config`, `/api/sd`, `/api/restart` |
| BF101 | Bench bring-up in one command | `Documents/Bench/hub_bringup.ps1` |
| — | SenML uplink on the CM5 topic contract | branch `maurice`, `hub_senml` |

## 3. Still open, and why

**Needs the board on a USB cable (nothing else can close these):**

- BF103/BF105 proof. The image writes but the board keeps booting the older
  application. The Temco ISP tool writes the app at `0x10000`; this project's
  factory slot is `0x20000`. Every app-only flash lands in unused flash. The
  running build answers `/scan` (200) and `/status`, and 404 on `/site`, so it
  is the older wired-web build, not this one.
  Fix prepared: `temco_partitions_isp.csv` puts the app at `0x10000`. Writing
  bootloader plus table plus app needs esptool on the bench, then every later
  ISP flash hits the live slot.
- BF81 image integrity, BF82 two boards in parallel, BF95 cutover proof,
  BF67 post-flash smoke suite, BF66 boot assertion, BF60 scale and survival.

**Code still to write:**

- BF44 users, roles and auth on the device HTTP server. No auth today.
- BF45 dual-slot OTA with rollback. `ota_0` is 1 MB; the image is 3.4 MB.
- BF58 InfluxQL subset on 8086 for existing Grafana dashboards.
- BF41 REST endpoints for screen images.
- BF43 trend page in T3000 WebView over the REST history.
- BF39 boot heap report at 240 MHz with every feature enabled.
- BF55 unit test harness for `hub_api`.
- BF80 release train, BF79 one manifest per build, BF64 one-shot flash script,
  BF65 Build-and-Flash in the IDE, BF68 iterate wrapper.
- BF104 Android commissioning app over `T3_Admin`.
- BF106 heartbeat LED: slow blink plus four blips.
- BF107 HUB2 board files under `Z:\Designs\PLCGroup\Hardware`.

## 4. Repo rule

See `Documents/Plan/REPO_STORAGE_RULE.md`. The working copy is
`D:\Xdrive\T3-programmable-controller-on-ESP32`. `C:\Xdrive` resolves to the
same storage on NUC1 (verified with a file written on D and read on C), so the
two names are one repo. The shared copy is
`Z:\TemcoSoftware\T3-programmable-controller-on-ESP32`, and it receives commits
by push.
