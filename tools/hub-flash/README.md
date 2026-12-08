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
