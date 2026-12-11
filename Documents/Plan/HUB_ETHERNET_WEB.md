# A wired hub could not serve anything

Branch `plc/hub-eth-web`, cut from `plc/trendlog-16m` (404040e).

## What was seen

The office LAN was swept for the hub before flashing anything.

| Address | Product | mini_type | loader | Result |
| --- | --- | --- | --- | --- |
| 192.168.0.191 | 88 | 30 (PROJECT_HUB) | 51 | Modbus 502 answers, **port 80 closed** |
| 192.168.0.220 | 88 | 29 | 53 | Modbus only |
| 192.168.0.226 | 88 | 29 | 53 | Modbus only |

Identity registers on 191 read back as `id=1`, `product=88`, `mini_type=30`,
`loader=51`, 69 points, which is the same signature the hub showed on 13
November. It moved address by DHCP; it did not change identity.

So the box is on the wire, alive, answering the site's own protocol, and serving
nothing else.

## Why

`wifi_web_server_start()` has exactly two callers, both in `wifi.c`, both inside
WiFi events:

- no stored credentials: SoftAP `T3_Admin`, then start;
- station connect, or station fail, or station timeout: start.

A hub with the W5500 populated and no WiFi takes neither branch. Modbus TCP is
started on its own path, so the box answers 502 and looks healthy from T3000,
while `/status`, `/hub`, `/metrics` and `/api/v1/*` never exist. Everything built
in the last branches is unreachable on exactly the deployment the site will use.

This is not a flashing problem. It would have looked identical after a perfect
flash.

## Change

`wifi_web_server.c` gains `wifi_web_server_watch_ethernet()`: registers an
`IP_EVENT_ETH_GOT_IP` handler and starts the server immediately as well, because
the address may already be up when `app_main` reaches the call.

`app_main.c` calls it right after `ethernet_init()`, gated on
`Modbus.mini_type == PROJECT_HUB`. The TSTATs keep their own path: on a TSTAT11
the start function stops the dynamic display API, so starting it on every device
would change behaviour nobody asked to change.

## Evidence

`cmake` exit 0, `ninja all` exit 0, `temco_app.bin` 3,527,520 bytes, no errors.

Not yet on hardware. This is the change that has to be on the box before any
other observation means anything, because until it is there the wired hub has no
surface to observe.

## Still true

The image is 3.5 MB and `ota_0` is 1 MB, so there is no over-the-air path and no
network upload path in the firmware: `start_fw_update()` only switches the boot
partition to factory and restarts. A flash needs a programming connection.
