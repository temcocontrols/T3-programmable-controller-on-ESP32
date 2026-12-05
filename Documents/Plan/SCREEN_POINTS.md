# Live point labels on deployed screens

Branch `plc/screen-points`. One commit. Cut from `plc/hub-screens`.

## Why

The editable screen set can now carry a hub status screen, but every value on it
is a placeholder. EEZ Studio and T3000 WebView build screens out of labels, and
a label with no value on it is not a screen a customer can use.

Before this change the renderer had no generic binding. `ui_json_bind.c` is a
generated table from a design name to a compiled global, so only the widgets the
compiled code already drives could show anything. A designer could add a label
called "Room temperature" and it would stay empty forever.

## What it does

A label whose design name is `pt_<point id>` takes its text from that point,
refreshed once a second:

| Design name | Shows |
| --- | --- |
| `pt_AI1` | the value of analog input 1 |
| `pt_BI2` | the value of digital input 2 |
| `pt_AO1` | the value of analog output 1 |
| `pt_BV3` | the value of binary variable 3 |

The ids are the ones the REST surface and the Prometheus surface already
publish, so a person who reads `/api/v1/points` sees the same names that go into
the screen file.

Whole numbers print without decimals: a digital point reads `0` or `1`, an
analog point at 21.0 reads `21`, anything else reads two decimals. A point that
does not exist, or has no description, shows `--` so a blank slot in the point
table is visible rather than silently zero.

## Why this is not a second point store

This is the whole point of the branch, and it is also the rule the rest of the
PLC work follows.

* The value comes from `hub_api_bind_get_point()`, which calls the same
  `get_point()` that answers `/api/v1/query`.
* `get_point()` reads `inputs[]`, `outputs[]` and `vars[]` in place, the same
  arrays Modbus FC3, BACnet, T3000 and the compiled screens read.
* Nothing is copied, cached, or written back. There is no new structure, no new
  NVS key, no new setting, and no new configuration page.
* The label only reads. A screen still cannot write a point, by design.

So if a point reads 21.5 on Modbus, on BACnet and on the panel, the label reads
21.5 too, because there is only one place the number lives.

## What changed

* New `main/TemcoScreen/ui_json_live.c` and `ui_json_live.h`: the name table
  (24 labels per built screen), the one second timer and the number format.
* `main/TemcoScreen/ui_json_render.c`: three insertion points, all one line.
  A label is noted while the screen is built, the table is cleared when built
  screens are deleted, and the refresh runs at the end of
  `ui_json_render_service()` so it shares the LVGL task and needs no task of its
  own.
* `main/HUB_Module/hub_api_bind.c`: `hub_api_bind_get_point()`, a two line
  accessor over the existing `get_point()`. This mirrors `hub_api_bind_walk()`,
  which the SenML uplink already uses for the same reason.

No CMake change is needed: `main/CMakeLists.txt` already globs
`TemcoScreen/*.c`.

## Limits, stated so a reviewer is not surprised

* Labels only. Panels, arcs and bar widgets are not bound.
* 24 labels per screen. A bigger screen logs a warning and leaves the extra
  labels alone; nothing crashes.
* One second. The panel does not need faster, and the read is a table walk with
  no I/O.
* The compiled UI is untouched: this only runs while the JSON UI is on the
  display.

## Merge story

A reviewer can read this branch without knowing anything about flash, the
trendlog ring or the API transport. It adds one small file, one accessor, and
three one line calls in a renderer, and it removes a limitation a designer would
hit on their first custom screen.

## Test

Not yet run on hardware. The compile proof is object level: `ui_json_live.c`,
`ui_json_render.c` and `hub_api_bind.c` build clean on the NUC1 tree, ESP-IDF
v5.5.5. On a board, load a screen with a `pt_AI1` label and compare it with
`/api/v1/points` while the input moves.
