# Energy chart - a trend line from the stored records

Branch: `plc/energy-chart`, cut from `plc/screens-plc-ui` (21ab494).
Why stacked: the chart lives on the PLC Group energy screen, which only exists
on that branch.

## The rule this follows

The chart draws data that is already stored. It reads the trendlog through the
same reader `/api/v1/query_range` uses. It keeps no samples of its own, sets no
interval, and starts no logging. A point's history has one source: the
`Str_monitor_point` records T3000 already writes.

## What was added

| File | Change |
| --- | --- |
| `main/TemcoScreen/ui_json_render.c` | `chart` widget type: line chart, point count, range, one series, colour |
| `main/TemcoScreen/ui_json_live.c` | chart table and redraw service; reads history, sorts it, plots it |
| `main/TemcoScreen/ui_json_live.h` | `ui_json_chart_note()`, scale and limit constants |
| `main/HUB_Module/hub_api.h` | `hub_api_history_read()` for local consumers |
| `main/HUB_Module/hub_api_prom.c` | that function: one call into the registered reader |
| `components/temco_dynamic_display/DefaultScreens/plc_energy_screen.json` | rows compressed, chart added under them |

## The design contract

A chart is a widget named `trend_<point id>`, the same way a live label is named
`pt_<point id>`:

```json
"trend_AI5": {
  "sub_type": "chart",
  "width": 460, "height": 100,
  "points": 60,
  "min": 0, "max": 20,
  "line_color": "#3ECF8E"
}
```

- `points` - how many sample slots the line has. 2 to 128, default 60.
- `min`, `max` - the vertical range in engineering units. Values are stored in
  tenths internally, so a 21.4 kW reading is 214.
- `line_color` - series colour; default `#3ECF8E`.
- Window - fixed at the last hour. A design that wants another span needs a new
  field, not a new store.

The point id is the whole binding. Rename `trend_AI5` to `trend_AI12` and the
chart reads AI12.

## Cost brakes

The trendlog reader walks 16 flash pages of 11 segments to find a point's
records, so a redraw is real work. Three brakes:

1. One redraw a minute per chart.
2. No redraw unless the chart's screen is the active screen. A hidden chart
   costs nothing.
3. One shared 128-sample buffer (1 KB) for all charts, filled and released
   inside a single redraw.

The redraw runs in the LVGL task, so it blocks drawing for the length of the
flash walk. On the bench this was not measured; if the panel stutters when the
energy screen opens, raise the period before changing anything else.

## Details that matter

- **Sorting.** The trendlog is a ring, so records come back in storage order.
  A line drawn in that order zig-zags at every wrap. The service sorts by
  timestamp first, oldest to newest.
- **Half-filled windows.** Newest sample goes to the right edge, older samples
  fill leftward, unused slots are `LV_CHART_POINT_NONE`. The line grows from
  the right instead of stretching time.
- **No records yet.** The chart clears to an empty chart. It does not draw a
  flat zero line, which would read as a real measurement of zero.
- **Read-only.** The chart is not clickable and not scrollable, so it cannot
  eat a swipe meant for the screen change.

## What this branch does not do

- No cursors, no pinch zoom, no axis labels, no legend.
- One series per chart. Two points on one screen means two charts.
- No history downsampling: the reader returns every record in the window and
  the last `points` samples are drawn. A point that logs every second loses
  detail, not correctness.

## Bench test

1. Flash the branch.
2. Open the energy screen from the home screen.
3. Confirm the caption, the four rows and an empty chart.
4. Let the point log for a few minutes, leave the screen, come back.
5. The line redraws and ends at the right edge.

If the line is flat at the top, `max` is below the point's value. If it is
empty after records exist, the point id in the design does not match a stored
point (`AI5` vs `AI05`).

## Build proof

`ninja all` exit 0. `temco_app.bin` 3,506,272 bytes (branch start 3,502,752).
Objects: `ui_json_live.c.obj` 37,068 B, `ui_json_render.c.obj` 409,268 B,
`hub_api_prom.c.obj` 83,116 B. Zero errors, zero warnings from the four changed
C files.

Known unrelated warning from the scratch tree: its default partition table
flags `ota_0` (1 MB) as too small for a 3.5 MB image. Check the shipping
partition CSV before flash.
