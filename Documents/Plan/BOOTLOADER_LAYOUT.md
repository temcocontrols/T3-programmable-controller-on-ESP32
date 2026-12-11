# HUB2 flash layout: what the bootloader actually does

Source: Chelsea's reply, 2026-12-10 10:36, subject "Re: HUB2 at 192.168.0.191 falls
back to the loader after each app write".

## Facts she gives

1. The layout is set by the Temco **custom bootloader**, written with
   `flash_download_tool_3.9.9_R2.exe`. The partition table inside the app image does
   not move the image on the board.
2. The bootloader fixes two app areas:

   | area | offset | size |
   |---|---|---|
   | factory | 0x20000 | 0x100000 (1 MB) |
   | ota_0 | 0x120000 | 0x600000 (6 MB) |

3. Every later `app.bin` write from the **Temco ISP tool** goes to **0x120000**.
4. The source partition table only feeds Espressif tooling and the build size check.
5. A build larger than the 1 MB factory entry still flashes and runs, because the
   live slot is the 6 MB ota_0. Bhavik's 3.2 MB build does.
6. The two definitions must match, or software OTA writes to the wrong slot.

## Consequences

- App writes go to **0x120000**. `tools/hub-flash/flash_full.ps1 -AppOffset 0x120000`.
- The source table now matches the bootloader: factory 0x20000/0x100000,
  ota_0 0x120000/0x600000, data areas from 0x720000.
- Build reports "Part 'factory' overflow 0x2755e0" and still completes. That line is
  expected: the factory entry is the 1 MB area, the image belongs in ota_0.
- Do not write the IDF `bootloader.bin` or `ota_data_initial.bin` to a production
  board. The custom bootloader and its ota state are part of the product.
- If otadata is left invalid, the unit falls back to the loader, which is the
  symptom Chelsea reported.

## Open question

Does the custom bootloader read `otadata`, or always boot ota_0 at its fixed offset?
