# Hub flash workbench

Tool that pushes the Temco application image to a hub over Modbus TCP, plus the
probes used to check the result. All files live in this repo. Nothing is kept in
`C:\Temp` any more.

## Layout

| Path | Content | Git |
| --- | --- | --- |
| `tools/hub-flash/ispauto.py` | Flash driver. Writes `AutoFlashFile.ini`, runs `ISP.exe`, polls the result. | tracked |
| `tools/hub-flash/watch_boot.py` | Reads HR4/5 after a flash to see the running version. | tracked |
| `tools/hub-flash/nudge_reload.py` | Sends the UDP reload nudge and reads the version registers. | tracked |
| `tools/hub-flash/rd_regs.py`, `rd_resume.py`, `mb.py`, `wr.py` | Small Modbus read/write helpers. | tracked |
| `tools/hub-flash/enter.py`, `jump_isp.py`, `flash.py`, `pre_flash.py`, `reboot_dev.py` | ISP enter and reboot helpers. | tracked |
| `tools/hub-flash/vendor/` | `ISP.exe`, `T3000.exe` and their DLLs. | ignored |
| `tools/hub-flash/logs/` | Flash transcripts and captures. | ignored |
| `scratch/hub-flash/` | One-off probes and old build logs. | ignored |
| `build/` | ESP-IDF build output. | ignored |
| `build/archive/` | Older images kept for rollback. | ignored |
| `tools/probe/` | Small probe firmware, GPIO23 blip test. | tracked source |

## Use

```
python tools/hub-flash/ispauto.py <ip> build/temco_app.bin tools/hub-flash/vendor 900
```

The tool writes `AutoFlashFile.ini` with `Command=1`, then reads `Command=2`
for success or `Command=4` for failure. `Command=2` means the packets arrived.
It does not prove that the hub booted the new image. Always check after the
flash:

```
python tools/hub-flash/watch_boot.py <ip>
```

## Known state, 2026-12-08

- Hub `192.168.0.191` accepts the full 3.5 MB image (3444 KB, 6890 packets,
  `Command=2`).
- The hub still serves the old page set after the flash. `/status` returns
  `{"ip","id","baud"}` and `/hub` returns 404. The new routes are not live.
- After the flash the hub showed only Modbus on 502, then a limited HTTP server
  with no `/status` answer. The boot partition was not switched to the new image.
- Next step: find why `esp_ota_set_boot_partition` does not take effect on this
  unit. The partition table on the device, not the table in this repo, decides
  the slot. Check the boot slot before any further flash.

## Known state, 2026-12-08 afternoon

- A clean build of `plc/hb-led-signature` now exists:
  `build/temco_app.bin`, 3,528,032 bytes. The duplicate `hub_heartbeat_start()`
  in `led_pwm.c` was removed before this build.
- The network flash completes: 3445 KB, `Command=2`, one resend, and the unit
  stores the new file MD5 in `HR1993..1996` (`EA0EBFDD E06B C793`).
- The unit still boots the old app after it. `/status` returns
  `{"ip","id","baud"}`, `/hub` returns 404.
- The vendor tool then stopped connecting. A second flash attempt did nothing,
  and the repo drivers (`install.py`, `catch_loader.py`) get no `ReceiveDHCP`
  reply. The unit no longer enters the network loader.
- At about 14:10 the setup page `POST /save` was used to force a restart. The
  unit went off the LAN: no HTTP, no Modbus, no ARP entry. It needs a power
  cycle, then a serial flash.
- `tools/probe/` now builds a bootstrap installer, `tools/probe/build/temco_app.bin`,
  375,936 bytes, that fits the 1 MB slot. It serves `/probe` with the true
  partition table and `POST /install` to write an app image into the 6 MB slot.
- Blocked: `COM4` (PL2303GT) gives `No serial data received` with esptool, stub
  or no stub. The ESP32 does not enter download mode from the host.
- To recover: power cycle the hub, put the ESP32 in download mode by hand
  (hold BOOT, tap RESET), then
  `esptool -p COM4 -b 460800 write_flash @build\flash_args` with the bootloader,
  partition table, otadata and app.

