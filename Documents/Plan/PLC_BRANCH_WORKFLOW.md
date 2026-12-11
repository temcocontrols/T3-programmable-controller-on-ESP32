# PLC Branch Workflow — note for Chelsea

Date: 2026-12-11
Branch on GitHub: `plc/main`
Base: `baf86c0` (plc/hub2-integration head, loader-evidence doc)

## Email draft

Subject: HUB2 / PLC branch — project outline and how we work together

Chelsea,

Thank you for the root-cause note. Your layout is now the reference:
factory 0x20000 / 1 MB, ota_0 0x120000 / 6 MB, ISP app target 0x120000.

Here is the project outline, in simple terms.

Goal: take the CM4 board out of the HUB2 and put the PLC features directly
on the ESP32-S3 HUB2. The board keeps one job: poll Modbus, keep trends on
microSD, serve the five-page web UI, and publish the point data.

What moves onto the hub:
1. Five-page web UI: Dashboard, Live Data, Alarms, History, Config.
2. Modbus master poll of the RS485 bus, unit 255.
3. Point database, 8 inputs and 8 outputs.
4. Trend log on microSD, 30 s period, ring file.
5. Read-only HTTP API plus MQTT uplink.
6. Screen JSON pages for the panel.

What stays on the server side: Grafana, InfluxQL gateway, SNMP trap
listener, WireGuard status. The hub only sends data.

Two lines of work:
- master branch: shared firmware for all T3 products. A feature goes to
  master only when it is safe for every product.
- PLC branch (`plc/main`): HUB2 and PLC work only. The bootloader layout,
  the HUB2 web UI, the microSD trend file and the CM4-replacement logic
  live here. Most of this work must not go to master.

How we work, in simple steps:
1. Work in your local repo. Keep your own branch for experiments.
2. Send small changes to the Z drive repo in your own branch. Small and
   often is better than one large drop. One topic per commit.
3. Open a pull request from your branch to `plc/main` on GitHub. Add a
   short note: what changed, what you tested, what is still open.
4. If a change is safe for every product, say so in the PR. We then open a
   second PR from `plc/main` to `master`.
5. Never write to `master` directly. Never force-push a shared branch.

The PLC branch now exists on GitHub. Its head is the loader-evidence
commit, so your bootloader facts are already the base of the line.

Open items I still need from you:
1. The shipped partition table file (csv or bin).
2. Confirmation that an app-only write at 0x120000 boots when otadata
   already points at ota_0.
3. A known-good HUB2 image, so the unit leaves loader mode on the bench.

Regards,
Maurice
Temco

## Send record

- Sent 2026-12-11 17:16 local, to chelsea@temcocontrols.com, subject
  "HUB2 / PLC branch - project outline and how we work together".
- Route: office relay 192.168.0.7:25. Message-ID
  `<179698060503.41808.1841274085882158404@temcocontrols.com>`.
- Plain-text body kept beside this note in `chelsea-email-body.txt`.

## Repo rule

- All files live in the D repo first: `D:\Xdrive\T3-programmable-controller-on-ESP32`.
- Then sync to the Z repo: `Z:\TemcoSoftware\T3-programmable-controller-on-ESP32`.
- Publish only to `plc/main` (Maurice's line). Never `master`, never `chelsea`.
- Chelsea works in her own branch and sends pull requests to `plc/main`.
