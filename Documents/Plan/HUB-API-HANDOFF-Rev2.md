# Handoff to Bhavik - HUB2 read-only REST API for Grafana (Rev2)

Status: first slice compiles and the full image links. Branch `hub-grafana-api`.
Commits `25a4330` (timestamps, port fallback) and `3deb9f1` (walker signature).
Push to GitHub is pending a network path; both commits are on the TVPC working copy
at `C:\temp\hub2-fw`.

## What this is

A PLC Group customer wants their own Grafana pointed at the hub. Rather than ship
our own dashboard, the hub exposes the two endpoints Grafana already understands
natively, so no plugin and no collector is needed on site:

- `/metrics` - Prometheus text format, for scraping
- `/api/v1/query`, `/api/v1/query_range`, `/api/v1/labels`, `/api/v1/series` -
  the Prometheus HTTP API that Grafana's built-in Prometheus datasource calls

Read only. Nothing in this surface accepts a write, a command, or a setpoint.

## What was already in your tree, and is not being rebuilt

Modem `A7608` bring-up and PPPoS, `hub_w5500.c`, `hub_network_manager.c`,
WireGuard, MQTT, SNMP, `temco_dynamic_display`, the trendlog store, and the
T3000-driven OTA path in `flash.c` / `start_fw_update()`. The API layer is a thin
read-only view over what those already hold; it owns no data of its own.

## What was added

Three files, all inside your tree:

| File | Size | Purpose |
| --- | --- | --- |
| `main/HUB_Module/hub_api.h` | 3.0 KB | the contract, three callbacks plus start/attach |
| `main/HUB_Module/hub_api_prom.c` | 15.3 KB | the five handlers, string builder, PSRAM buffers |
| `main/CMakeLists.txt` | +1 line | registers `HUB_Module/hub_api_prom.c` |

Nothing runs until something calls `hub_api_start()` or `hub_api_attach(handle)`,
so merging this changes no existing behaviour.

## Questions I had written down, answered from your code instead

These were open in Rev1. Your source answered all four, so please treat them as
settled rather than as asks:

1. **Point identity.** `Point_Net` carries `number`, `point_type`, `panel`,
   `sub_id`, `network_number`. Point ids are therefore the native T3000 form
   (`AI1`, `AV12`, `AO3`, `BI2`...), with a panel prefix only when `panel != 0`.
   That is also the `point` label, so a customer's existing dashboards read the
   same names they see in T3000.

2. **Trend record layout.** `Str_mon_element` is 16 bytes:
   `index` (u8, monitor number), `time` (u32), `point` (`Point_Net`),
   `value` (u32), `mark` (u16, always `0x0a0d`). A 4 KB page holds 256 elements,
   written by `save_trendlog()` and read back at `seg * 400` for segments 0-9
   plus 96 bytes for segment 10. With `MAX_TREND_PAGE` 16 that is a 4096-sample
   ring (`MAX_MON_POINT_FLASH` 256 per page, `MAX_MON_POINT_READ` 25 per read).

3. **Timestamp.** Every record already carries one: `element.time` is
   `get_current_time()`, stored byte-swapped, so it reads back big endian. The API
   exposes it as `ts` and `/api/v1/query_range` emits real sample times. Live
   samples leave `ts` at 0 and the layer fills in wall clock through
   `hub_api_set_clock(get_current_time)`, so Grafana plots against real time
   rather than `esp_timer` uptime.

4. **Port 80.** `wifi_web_server.c` owns it, so `hub_api_start()` tries 80, and
   on failure logs a warning and takes 8080 rather than fighting for the handle.
   `hub_api_attach(void *httpd_handle_t)` still exists if you would rather hand us
   yours and keep one server.

## Still yours to decide - two, both policy

1. **History depth.** The ring is 64 KB, 4096 samples. At one sample per minute
   that is about 2.8 days, which is probably too short for a customer who wants
   to look back a month. The board has microSD on J14. Do we extend the trend
   store onto the card, or do we state the retention limit and let Grafana keep
   the long history on their side? (Grafana storing history is the cheaper answer
   and needs no firmware change.)

2. **Who may read.** The endpoints are anonymous read-only today. Do we reuse the
   T3000 security model, or accept that a read-only LAN endpoint needs no login?
   Answer changes nothing structurally - `hub_api_attach()` can sit behind
   whatever you already do for the web UI.

## Build notes, so the next person does not lose a day

The image builds clean, `temco_app.bin` is 3,332,368 bytes. Five things cost time
and are worth a one-line fix in the repo:

1. **`EXTRA_COMPONENT_DIRS` in the root `CMakeLists.txt` uses `set()`**, so a
   `-D` override on the command line never survives, and `temco_bacnet` /
   `temco_IO_control` live at project root where IDF does not look. A clean clone
   therefore cannot resolve them. Either `list(APPEND ...)` them, or nest them
   under `components/`.
2. **The root `driver/` directory is a stale vendored copy of IDF's `driver`.**
   It requires `esp_ipc`, which IDF 5.5 removed. If it is on the component path
   the build dies with `Failed to resolve component 'esp_ipc' required by
   component 'driver'`. Leave it off; `main` then resolves the real IDF driver.
3. **`dependencies.lock` goes stale.** If any `managed_components/*/idf_component.yml`
   is newer than the lock, the manager re-solves, and on a box that cannot reach
   the registry it then fails on `esp_tinyusb -> tinyusb >= 0.14.2`. Touching the
   lock makes it use the cached components and build offline.
4. **`sdkconfig.old` is the hub config** (esp32s3, 32 MB flash, octal PSRAM,
   `temco_partitions.csv`). Running `idf.py set-target esp32s3` regenerates
   defaults and silently drops all of it, including PSRAM.
5. **`ota_0` is only 1 MB while the image is 3.33 MB.** The linker reports
   `overflow 0x22d910`. `factory` holds it fine, so flashing works, but the OTA
   path you already built cannot hold an image this size. Either `ota_0`/`ota_1`
   grow to 3.5 MB each in `temco_partitions.csv`, or the app has to shed weight.

## Wiring it up

```c
#include "HUB_Module/hub_api.h"

hub_api_set_point_source(my_walker);      // walks the live point tables
hub_api_set_point_getter(my_get);        // one point by id, for /query
hub_api_set_history_reader(my_history);  // trendlog, oldest first, honours t_from/t_to
hub_api_set_clock(get_current_time);     // wall clock, not uptime
hub_api_start();                         // 80, or 8080 if 80 is taken
```

`my_walker(emit_ctx, emit)` calls `emit(emit_ctx, &point)` per live point and
fills `hub_api_point_t{ name, point_id, unit, value, valid, ts }`. Name is
sanitised by the API layer; `point_id` is sent verbatim as the `point` label.

## Test on the bench

```
curl http://<hub>/metrics | head
curl 'http://<hub>/api/v1/labels'
curl 'http://<hub>/api/v1/series?match[]=t3_ai1'
curl 'http://<hub>/api/v1/query?query=t3_ai1'
curl 'http://<hub>/api/v1/query_range?query=t3_ai1&start=1733000000&end=1733086400&step=60'
```

Then in Grafana: add a Prometheus datasource, URL `http://<hub>`, no auth, and it
will discover every point through `/api/v1/series`. If the customer's existing
dashboards turn out to be InfluxQL rather than Prometheus, say so - a read-only
InfluxQL shim can sit on the same query engine, but I would rather not write it
until we know they need it.

## What is not touched

No changes to `app_main.c`, `wifi_web_server.c`, the point tables, the trendlog
writer, or the partition table. The API layer reads; it never writes.
