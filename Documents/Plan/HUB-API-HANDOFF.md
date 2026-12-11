# Hub REST / Grafana API - handoff to Bhavik

**From:** Maurice's side (Doubao)
**Branch:** `hub-grafana-api`, commit `4f1a2ec`, branched from `HubDocument` at `6451e4a`
**Status:** first slice written, not yet compiled. ESP-IDF 5.5.5 is installing on the build box.
**Why you are reading this:** the hub is your code. This adds an HTTP surface on top of it, and every place where it touches your work is listed in section 5 for you to approve or change.

---

## 1. What we are trying to achieve

A customer with Grafana must be able to point it at the hub and get data, without a plugin, a proxy, an agent or a Linux box in the middle.

That is the whole requirement. It replaces the Pi that PLC Group currently buys for the dashboard side.

The shape chosen is the Prometheus HTTP API, because Grafana ships that datasource built in. Nothing proprietary, no Influx server, no Mosquitto broker on the device.

---

## 2. What already exists in your tree (so we do not rebuild it)

Confirmed by reading the code, not by asking:

- LTE modem and PPPoS: `HUB_Module/a7608.c`, `hub_lte_pppos.c`
- Ethernet: `hub_w5500.c`, `ethernet_task.c`
- WireGuard: `WireGuard_App/`, `components/esp_wireguard/`
- MQTT: `Mqtt_Handler/`
- SNMP: `hub_snmp.c` over `components/snmp_agent/` (uSNMP)
- OTA: `start_fw_update()` in `app_main.c`, T3000 ISP enter-bootloader path, `flash.c` call sites
- Trend log: partition `trendlog`, `TRENDLOG_ADDR 0x10000`, 16 pages x 4 KB, `save_trendlog()`, `read_trendlog(page_total, seg)`
- Screens: `components/temco_dynamic_display/` plus `TemcoScreen/`
- Point engine, alarms, schedules, SMTP, SNTP, NVS config

We are not replacing any of it. We are exposing it.

---

## 3. What we added

Three files, 541 lines, nothing else touched.

| File | Purpose |
|---|---|
| `main/HUB_Module/hub_api.h` | The contract. Three setters: point source, single-point getter, history reader. |
| `main/HUB_Module/hub_api_prom.c` | Handlers: `/metrics`, `/api/v1/query`, `/api/v1/query_range`, `/api/v1/labels`, `/api/v1/series`. Read-only. |
| `main/CMakeLists.txt` | One added line: `"HUB_Module/hub_api_prom.c"`. |

Design decisions worth your attention:

1. **Callbacks, not direct calls.** The API layer never touches the point tables. Whoever knows the tables registers a walker. That keeps your point code untouched and lets us test the API against a stub.
2. **Read-only.** No endpoint accepts a write. Deploying screens is the one exception and it lives in a separate file (WP3, not yet written).
3. **PSRAM only.** Every response is assembled in PSRAM, capped at 96 KB. Internal SRAM is the scarcest thing on this board and this must not compete with BACnet or WireGuard.
4. **Attach, do not fight for the port.** `hub_api_attach(handle)` registers handlers on an existing httpd. `hub_api_start()` exists but should probably never be called, because `wifi_web_server.c` already owns port 80.
5. **Metric naming.** Point identity is sanitised to `t3_<name>` as the metric name, and carried unchanged in a `point` label, so Grafana shows real names and nothing is lost to sanitisation.

---

## 4. How it is meant to be wired

```c
// once, at init, in hub product type only
hub_api_set_point_source(hub_points_walk);     // WP1
hub_api_set_point_getter(hub_points_get);      // WP1
hub_api_set_history_reader(hub_trend_read);     // WP2
hub_api_attach(existing_httpd_handle);         // from wifi_web_server.c
```

WP1 and WP2 are the adapters we are asking bots to write against your tables. If you would rather write those two yourselves, that is entirely reasonable and probably faster - they are the only parts that need knowledge of `ud_str.h`.

---

## 5. Points that need your decision

These are the places where our guess could be wrong. Each one is small and isolated.

1. **Port 80 ownership.** `wifi_web_server.c` already starts an httpd. We want to attach to it rather than start a second server. Is that handle reachable, or should we have `wifi_web_server.c` call `hub_api_attach()` itself? We have not edited your file.
2. **Point identity.** We propose `AI1`, `AO3`, `AV12`, `BI2`, `BO1`, `BV7` - panel/sub/point derived. Does that match what T3000 shows, or should we mirror the T3000 `panel.sub` notation instead? Whichever you pick becomes permanent once a Grafana dashboard is built on it.
3. **Trend record timestamps.** `read_trendlog(page_total, seg)` gives us 400-byte segments and 16 pages. We need to know where the timestamp sits inside a record, and the sample interval. Until we know, `/query_range` returns "now" for every sample, which is obviously wrong.
4. **Trend ring size.** 64 KB total. For Grafana that is days, not months. We plan to extend to microSD (J14) with the ring kept as a hot cache. Objection?
5. **User model.** For auth we plan viewer/operator/admin with credentials in NVS. Is there an existing T3000 user model on the device we should mirror instead of inventing one?
6. **Second httpd.** If you would rather keep the display REST API (`/api/eez-device/*`) on its own port, say so now, otherwise everything lands on 80 behind one auth layer.

---

## 6. How to test it without a dashboard

```bash
curl http://<hub-ip>/metrics
curl "http://<hub-ip>/api/v1/query?query=t3_AI1"
curl "http://<hub-ip>/api/v1/query_range?query=t3_AI1&start=1700000000&end=1700003600&step=60"
curl http://<hub-ip>/api/v1/series
```

In Grafana: Connections, Data sources, Prometheus, URL `http://<hub-ip>`, Access Server, scrape interval off. Panels then come from `/api/v1/query_range` alone.

Acceptance for the first slice: `/metrics` lists every configured point, and the count matches T3000.

---

## 7. How we will keep out of your way

- Every bot branches from `hub-grafana-api`, never merges `HubDocument` into its branch.
- `main/CMakeLists.txt` has exactly one owner. Everyone else sends a filename.
- `app_main.c` is touched by nobody without asking. Two work packages need one line each there and they are serialised.
- We do not touch `modbus.c`, `flash.c`, `ud_str.h`, `user_data.h`, or the point tables without your agreement.
- No commits on the SMB share.
- Build gate: nothing is marked done until it compiles for `esp32s3` with IDF 5.5.x.

---

## 8. What is already finished on our side

- Architecture and feasibility: `HUB-ARCHITECTURE-Rev4.md`
- Parallel build split, 11 work packages: `HUB-BUILD-PLAN-PARALLEL-Rev1.md`
- This API skeleton, committed and pushed
- Task rows BF39 to BF56 in Postgres `project.todos`, area `PLC Hub`

## 9. What we need back

Answers to the six questions in section 5, and a decision on whether you or the bots write the two adapters (WP1, WP2). Everything else can proceed in parallel either way.
