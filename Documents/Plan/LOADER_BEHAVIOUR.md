# HUB2 loader behaviour, proved from the loader source

Date: 2026-12-11
Source of proof: `Z:\TemcoSoftware\T3_Bootloader` (project Chelsea placed on Z, folder created 11:35 today).

## Flash layout, as built into the loader

`T3_Bootloader\temco_partitions.cvs` (note the spelling in the file name) declares:

| Partition | Type | Offset | Size |
|---|---|---|---|
| nvs | data/nvs | 0x9000 | 0x10000 |
| otadata | data/ota | 0x19000 | 0x2000 |
| phy_init | data/phy | 0x1B000 | 0x1000 |
| factory | app/factory | 0x20000 | 0x100000 (1 MB) |
| ota_0 | app/ota_0 | 0x120000 | 0x600000 (6 MB) |
| matter | data/nvs | 0x720000 | 0x40000 |
| screen_data | data/spiffs | 0x760000 | -0x800000 (to 0x800000) |
| storage | data/nvs | 0x800000 | 0x800000 (8 MB) |

This matches Chelsea's mail: the app target is ota_0 at 0x120000, with 6 MB of room.

## The loader does use otadata

The loader is not a fixed-offset jumper. It flashes through the normal OTA API and rewrites the boot entry:

- `main/app_main.c`: `esp_ota_get_next_update_partition(NULL)` at lines 1023 and 1098, `esp_ota_write_with_offset` at 223, `esp_ota_mark_app_valid_cancel_rollback` at 496.
- `main/temco_dfu.c`: `esp_ota_get_next_update_partition` at 273, `esp_ota_end` at 569, `esp_ota_set_boot_partition` at 586.

`esp_ota_set_boot_partition` writes otadata. So the boot slot comes from otadata, not from a hard-coded address. The fixed 0x120000 offset only sets *where* the update partition is; *which* slot boots is otadata.

Consequence: an app-only write at 0x120000 boots only if otadata already points at ota_0 and holds a valid sequence. If otadata is blank or points at factory, the image sits at 0x120000 and never runs. That is the loader-fallback state seen earlier.

## What this settles and what it does not

Settled:
1. App offset for the Temco ISP tool is 0x120000.
2. The loader writes via esp_ota and sets the boot partition itself, so a loader-driven flash does set otadata.
3. A 3.63 MB image fits in 6 MB with no overflow at run time.

Not settled:
1. Whether otadata on this unit currently points at ota_0. A read of otadata (0x19000, 0x2000) is the direct test.
2. Our `temco_partitions.csv` still differs from the loader table below 0x800000: we place screen_data at 0x780000 and storage at 0x760000, and trendlog at 0x980000. The loader table gives screen_data 0x760000 and storage 0x800000. Runtime mapping comes from the table at 0x8000, but a mismatch can make the loader and the app disagree about data areas. This must be resolved before any OTA path is trusted.

## Access blocker, checked 2026-12-11 13:1x

- `GET http://192.168.0.191/status` returns 200 `{"ip":"192.168.0.191","id":10,"baud":9}` (old app).
- Ports 80 and 502 are open. Ports 10000 and 10001 are closed, so the loader is not listening.
- No USB cable is attached to HUB2.

So the unit cannot be written from here right now. To flash, the loader must be brought up again on the network, or the board must be put on the bench over USB.
