# WebView: screen wallpaper (`bg_image`) and incremental deploy

Hand-off for the T3000 WebView / Design Hub team. Firmware on TSTAT11 already implements the device side. **Do not change firmware for this.** The hub still imports a screen as a colour-only panel, so Load from device shows a flat colour while the LCD shows the Temco wallpaper.

---

## 1. What the device does today

Factory screens on the panel look like a full-screen wallpaper, not `#000000`. That image is no longer hardcoded over every JSON screen. It is a file-level field:

```json
{
  "bg_color": "#000000",
  "bg_image": "background",
  "bitmaps": [],
  "fonts": [],
  "widgets": { }
}
```

Firmware (`ui_json_render.c` `build_screen()`):

| `bg_image` in the screen JSON | What the LCD paints |
| --- | --- |
| `"background"` (or any other bitmap name) | That image, opaque, full screen |
| `""` (empty string) | `bg_color` only — no wallpaper |
| Field omitted | Legacy: compiled `ui_img_background` (old files still look the same) |

Factory name `"background"` is a **built-in** RGB565 image in the firmware. The same pixels are also seeded to SPIFFS as `images/background.json` so REST can serve a PNG:

```
GET /api/eez-device/images/pull/background
```

Response shape matches every other bitmap (same as `wifisym`, etc.):

```json
{
  "name": "background",
  "width": 480,
  "height": 320,
  "color_format": "NATIVE",
  "png_base64": "<base64 PNG>",
  "data_base64": "<same>",
  "image": "data:image/png;base64,<same>"
}
```

Pull this when a screen lists `"background"` so the editor can draw the wallpaper. Skip/fail that pull and the hub stays a flat colour — that is the current bug.

---

## 2. Import (device JSON → `.eez-project`)

File: `src/lib/eez-studio/project-editor/build/firmware-loader.ts`

Today the loader always builds a full-screen panel from `bg_color` only (`MAIN.DEFAULT.bg_color`). It never reads `bg_image` and never adds that name to `project.bitmaps`.

Required:

1. Read `json.bg_color` as now.
2. Read `json.bg_image`:
   - **string, non-empty** → that bitmap name.
   - **`""`** → colour only; do **not** set `bg_img_src`.
   - **omitted** (old device files) → treat as `"background"` so Load from device still matches the LCD.
3. Put the wallpaper on the existing full-screen background panel:

```ts
localStyles.definition.MAIN.DEFAULT = {
  bg_color: bgColor,
  ...(bgImage ? { bg_img_src: bgImage } : {}),
};
```

EEZ property name is `bg_img_src` (LVGL 9 maps it to `bg_image_src`).

4. Collect the name into `allBitmaps` the same way `json.bitmaps[]` is collected, so `device-import.ts` step 4.5 calls `pullImage("background")`.

`device-import.ts` already writes `bmp.image = data:image/png;base64,...` from `data_base64`. No change there if the name is on `project.bitmaps`.

---

## 3. Export (`.eez-project` → device JSON)

File: `src/lib/eez-studio/project-editor/build/firmware-export.ts`

Today export writes `bg_color` and, for a non-theme colour, a child panel named `BgPanel`. It does not emit `bg_image`.

Required:

1. From the identifier-less full-screen background panel (the one `isBackgroundPanel()` already skips), also read:

```ts
localStyles.definition.MAIN.DEFAULT.bg_img_src
```

If missing, try the same on `LVGLScreenWidget`.

2. Emit a file-level field:

```ts
bg_image: bgImage || ""   // "" = colour only; firmware must not paint wallpaper
```

3. If `bgImage` is set, add it to that screen’s `bitmaps[]`.

4. **Stop emitting `BgPanel` for a custom colour** once `bg_image` is in the file. Firmware paints `bg_color` when `bg_image` is `""`. A colour panel on top of the wallpaper was only needed when firmware always covered `bg_color` with `ui_img_background`.

Keep `BG_PANEL_CHILD_NAME` / the “already has a full-screen panel” guard if you still strip the import panel; do not add a **second** colour panel.

---

## 4. Incremental deploy (optional)

File: `src/t3-react/features/design-hub/services/deployService.ts`

After a 2-screen PUT the hub still posts `POST /api/eez-device/ui-mode`. On **older** firmware that wiped all 15 cached screens and prewarmed them.

**Current TSTAT11 firmware:**

- Each `PUT /api/eez-device/screens/:name` invalidates **that screen only** and rebuilds it if it is on the LCD.
- `POST /ui-mode` while already in JSON mode does **not** full-reload (`UI mode already json — skip full rebuild`).

No hub change is required for the 15-screen rebuild. Optional cleanup: skip `setUiMode` after incremental PUT when status already reports `ui_mode: "json"`. Keep the POST if you still support older panels.

---

## 5. Device JSON examples

Factory (wallpaper):

```json
{
  "bg_color": "#000000",
  "bg_image": "background",
  "bitmaps": ["background"],
  "fonts": [["lv_font_montserrat_40", 40]],
  "widgets": {
    "StartUpScreen": {
      "type": "Widget",
      "sub_type": "screen",
      "x_pos": 0,
      "y_pos": 0,
      "width": 0,
      "height": 0,
      "children": { }
    }
  }
}
```

Colour only (user picked `#3F9350`, no wallpaper):

```json
{
  "bg_color": "#3F9350",
  "bg_image": "",
  "bitmaps": [],
  "fonts": [],
  "widgets": { }
}
```

Custom wallpaper (any bitmap already pushed with `POST /api/eez-device/images/push`):

```json
{
  "bg_color": "#000000",
  "bg_image": "my_wallpaper",
  "bitmaps": ["my_wallpaper"],
  "widgets": { }
}
```

Do not use the name `"background"` for a custom PNG. Firmware treats that name as the compiled factory image.

---

## 6. Files to touch in WebView

| File | Change |
| --- | --- |
| `src/lib/eez-studio/project-editor/build/firmware-loader.ts` | Read `bg_image`; set `bg_img_src` on the import panel; collect bitmap |
| `src/lib/eez-studio/project-editor/build/firmware-export.ts` | Emit `bg_image`; stop colour-only `BgPanel` |
| `src/lib/eez-studio/project-editor/build/device-import.ts` | None if bitmaps are collected (already pulls by name) |
| `test/vitest/__tests__/screen-background-panel.test.ts` | Assert `bg_image` round-trip; colour-only is `""` and no extra `BgPanel` |
| `test/vitest/__tests__/firmware-export.contract.test.ts` | Envelope may include `bg_image` |
| `src/t3-react/features/design-hub/services/deployService.ts` | Optional: skip `setUiMode` after incremental PUT on JSON-mode firmware |

---

## 7. Suggested tests

- Colour-only (`bg_image: ""`, `bg_color: "#3F9350"`) round-trips with **no** `BgPanel` child and `bg_image === ""`.
- Factory (`bg_image: "background"`) round-trips; `bitmaps` contains `"background"`.
- Omitted `bg_image` on import is treated as `"background"` (legacy LCD wallpaper).
- Existing “do not emit a second full-screen panel” still holds.

---

## 8. How to verify on a flashed TSTAT11

1. `GET /api/eez-device/images/pull/background` → 200, PNG in `data_base64`.
2. `GET /api/eez-device/screens/start_up_screen` → JSON has `"bg_image": "background"` on factory seed (revision 0). Revision-1 files that were saved before this firmware may omit the field; import must still assume `"background"`.
3. Load from device in Design Hub: start-up / home show the same wallpaper as the LCD, not a flat black panel.
4. Deploy two edited screens: device log should show `invalidated cached screen …` / `JSON UI refreshed: <name>`, **not** `prewarm: 15 screen(s) queued`.
)
