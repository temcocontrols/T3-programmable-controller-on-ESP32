# The PLC Group operator pages, on our panel

Revision: 1. Date: 2026-12-07. Branch: `plc/screens-plc-ui`, cut from `plc/screen-points`
(662c150), because the editable screen set and the `pt_<id>` label binding must exist
before a second and third screen can join the set.

## What their UI actually is

Found in their own files, not guessed:

- **Front end.** `Z:\TemcoSoftware\PLC-PIE\out\fe-build.tar.gz` is the shipped AQue web
  app. Its router carries these paths: `/dashboard`, `/add_hardware`, `/config_mapper`,
  `/aricons-screen`, `/nosensors-screen`, `/energy_history` (with `/solar`, `/battery`,
  `/environmental`, `/wind`), `/gen-scheduling`, `/login`.
- **Shell.** The navigation bundle names the menu: Dashboard, Energy History (Solar,
  Battery, Environmental, Wind), Gen Schedule, Graphs, Configuration, HVAC, Operational
  Mode, Settings. Its header carries Site, Controller, Gateway, Connected/Disconnected,
  user and language.
- **Entry screen.** `Z:\TemcoSoftware\PLC-PIE\out\shots\aque-dashboard-1600.png` shows the
  login card: dark background, blue accent, AQue mark, Site ID and Version 3.9.0_ep.
- **Server side.** `Z:\TemcoSoftware\PLC-PIE\src\app\app.py` is Flask with `index.html`
  and `upload.html` templates plus file upload routes. So their site has a React
  dashboard for the operator and a small Flask page for file drops.

Their UI is a browser app reading a database. Ours is a 480x320 panel reading the live
point table. The mapping therefore keeps the *pages and the words* and replaces the
*data path*.

## What this branch adds

Two screens in the editable JSON set, in our own format, so a site edits them in the
same editor as every other Temco screen:

| file | root widget | mirrors |
| --- | --- | --- |
| `DefaultScreens/plc_home_screen.json` | `PlcHome` | their `/dashboard`: four KPI tiles and navigation |
| `DefaultScreens/plc_energy_screen.json` | `PlcEnergy` | their `/energy_history`: Solar, Battery, Environmental, Wind |

Registrations, one line each: the component `CMakeLists.txt` embed list,
`k_screen_slots[]` in `dynamic_display_api.c`, and `DEFAULT_SCREENS[]` in
`screen_flash_store.c`.

## The value binding, and why it is not a second data store

Each value label is named `pt_<point id>`. `ui_json_live.c` fills it once a second from
`hub_api_bind_get_point()`, which reads the same arrays Modbus FC3, BACnet, T3000 and the
compiled screens read. Nothing is copied, cached or written.

The ids used on the two screens, and what a site maps onto them:

| screen | label | suggested field from their dashboard |
| --- | --- | --- |
| PlcHome | `pt_AI1` | Solar kW |
| PlcHome | `pt_AI2` | Battery state of charge, % |
| PlcHome | `pt_AI3` | Load kW |
| PlcHome | `pt_AI4` | Grid kW |
| PlcEnergy | `pt_AI5` | Solar total |
| PlcEnergy | `pt_AI6` | Battery total |
| PlcEnergy | `pt_AI7` | Environmental |
| PlcEnergy | `pt_AI8` | Wind |

**These eight are placeholders until a site names its points.** The ids are the ones the
site's own T3000 point table already uses. If a site puts solar on `AI12`, the label is
renamed to `pt_AI12` in the editor and nothing else changes. That rename is the whole
integration step, and it is why no site-specific map was hard-coded here.

## What it deliberately does not do

- **No login screen.** Their app opens with a user name and password. The hub has no user
  store, and a login that protects nothing would be worse than none. Access control is
  still the open question on the API branch.
- **No charts.** Their energy page draws history. The JSON renderer binds labels, not the
  LVGL chart widget, and a chart needs a trendlog query per series. That is a separate
  branch with its own cost, and it should follow the trendlog read path, not precede it.
- **No tabs.** Their Energy History has four sub-pages. Ours is four rows on one panel,
  because a 480-wide screen has room for rows and a tab bar would cost half the height.
- **No site name, gateway block or language switch.** Those are shell decoration in a
  browser. The panel has one job per screen.

## Deploy

On a board already on the network, either push the two files with the editor or:

```
python tools/deploy_defaults.py --host <board> --screens plc_home_screen --screens plc_energy_screen
```

`deploy_defaults.py` publishes only the files staged in that transaction, so deploy the
full set afterwards, or run `POST /api/eez-device/reset-defaults` to reseed everything
from the image.

## Proof

Both JSON files parse as strict JSON. `screen_flash_store.c` and `dynamic_display_api.c`
compile clean on NUC1 (ESP-IDF v5.5.5), and the build generates
`plc_home_screen.json.S` (63,215 B) and `plc_energy_screen.json.S` (56,135 B), so the
embedded symbols the table references exist. Nothing has run on a panel yet: the first
board test is a `pt_AI1` label moving while `/api/v1/points` shows the same number.
