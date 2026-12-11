# Site page - the hub serves its own dashboard

Branch `plc/site-page`, cut from `plc/query-range-group` (9cd5560).

## Why

The CM5 was not only a data pump. It also served the operator page: dashboard,
energy history, point list. Take the box away and a site loses the screen it
looks at, even though every number behind it is still on the hub. The API
answers, but a technician cannot read JSON on a phone and call that a dashboard.

This branch serves one page from the hub image:

```
http://<hub-ip>/hub
```

## What it shows

1. Trend chart at the top, four windows (1 h, 6 h, 24 h, 7 d), one line per
   point, up to eight points, each line can be switched off from the legend. The
   series come from `/api/v1/query_range`, so the page plots exactly the records
   the trendlog holds; it does not resample or invent points.
2. Live point cards under the chart: value, unit, age. A point that has not
   updated in 15 minutes is shown in amber rather than as if it were current.
3. Full point table with a filter box, every point the hub reports, with age.
4. Header: IP, product, hardware, firmware revision from `/status`, and links to
   `/metrics` and `/api/v1/points`.

Refresh: live data every 5 s, history every 60 s. Read-only; nothing on the page
writes to the controller.

## How it is built

- `main/webui/site.html`, one file, no external requests, no CDN, no build step.
  It is embedded with `EMBED_TXTFILES` and served from rodata, so there is no
  file system copy to lose or half-write.
- Registered on the same httpd handle as `/status` and `/api/v1/*`, one origin,
  so no CORS work and no second server. Handler count 11 of 16.
- `/status` gains `"ui":"/hub"` so a technician who only knows `/status` can find
  the page.

## Evidence

Build: `cmake` exit 0, `ninja all` exit 0, `temco_app.bin` 3,526,624 bytes. The
page occupies 12,764 bytes of rodata; symbols `_binary_site_html_start` and
`_binary_site_html_end` are in the elf.

Behaviour: `C:\Temp\ui_test\harness.js` runs the page script in Node against
payloads copied from the firmware source, not invented: `/api/v1/points` sends
`value` as a string, `query_range` sends one series per point with
`[seconds,"%.4f"]` values.

```
fetch calls: 8
series: AI1=120 AI2=120 AI3=120 AI4=120 AI5=120 BI1=120
canvas ops: 766
PASS
```

The first run failed, and the failure was real: the page asked for history
before the point list had arrived, so the chart stayed empty until the sixty
second timer. Fixed by asking again once the list arrives. That is the kind of
defect a screenshot would have shown only by luck.

Not done: no browser rendering check on the hub itself, and no test on a phone.
The layout is plain CSS and was written for a 390 px wide screen first.

## What this page does not replace

The CM5 application also configured things: mapping points to hardware, adding a
device, scheduling a generator, changing operational mode, and writing registers
through GraphQL. None of that is here, and it should not be: a read-only page is
a security property of this firmware. Those functions stay on T3000 and on the
BACnet and Modbus tools, or they become a separate decision.
