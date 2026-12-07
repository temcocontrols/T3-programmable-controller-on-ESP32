# Trendlog at sixteen megabytes

Branch `plc/trendlog-16m`, cut from `plc/integration` (1326018).

## Why

The four megabyte ring from `plc/trendlog-depth` holds 262,144 records. That is
22.8 days with 8 points at one minute, and 2.8 days with 64 points. A site with
a full PLC point list gets under three days of history from a box that replaces
a CM5 running InfluxDB. Three days is not a history, it is a debugging window.

The flash is 32 MB. Before this branch it used 13.5 MB. Sixteen megabytes of the
free space is the cheapest fourfold depth available: no format change, no
compression, no change to how a record looks.

## What changed

```
trendlog  data  spiffs  0x980000  0x1000000     (was 0x400000)
```

4096 pages of 4 KB, 256 records each, 1,048,576 records.

| Points at 60 s | Records per day | Days held |
| --- | --- | --- |
| 8 | 11,520 | 91 |
| 16 | 23,040 | 45 |
| 32 | 46,080 | 22 |
| 64 | 92,160 | 11 |

Wear spreading improves with it: 4096 sectors instead of 1024.

## Memory, and why it moved

Three buffers had to stop being static, because their size follows the ring:

| Buffer | Old | New | Where |
| --- | --- | --- | --- |
| Page index `s_tlog_time` | 4 KB static | 16 KB | PSRAM, taken once |
| Page order in range query | 8 KB on the stack | 8 KB | PSRAM per query, freed |
| Page list in the API | 8 KB static | 8 KB | PSRAM, taken once |

The order buffer was the dangerous one: at 4096 entries it would have been an
8 KB automatic variable on an 8 KB httpd task stack. It never showed with 1024
pages because the stack had room to spare. This branch moves it before it can
bite.

Each allocation falls back to internal heap if PSRAM is absent. If the page
index cannot be allocated the store refuses to run rather than silently
recording into a ring it cannot index.

## Cost at boot

The index build reads one 16 byte head from each of 4096 pages, so the first
range query after boot pays for 4096 small partition reads, roughly a third of a
second. It was 1024 before. Queries after that read only the pages that can hold
the window, which is what keeps a deep ring as cheap to query as a shallow one.

## What it does not do

- No migration. The old 4 MB ring's records are not moved, and the first boot
  after the flash writes over them in place. A unit that is updated keeps no
  history from before the update.
- Full flash only. An app-only update carries no partition table and keeps the
  old 4 MB window; the code handles that, it just records less.
- The record format is unchanged, so `/api/v1/query_range`, the dashboard and
  Grafana need no change.

## Evidence

`cmake` configure exit 0, `ninja all` exit 0, `temco_app.bin` 3,527,264 bytes.
The built `partition-table.bin` was read back and decoded: label `trendlog`,
offset `0x980000`, size `0x1000000`, 16 MB. No new warnings; the remaining ones
in `flash.c` predate this work.

One defect of my own, caught by the compiler and fixed: a bad string escape put
literal text after an `#include` on line 16, which produced "extra tokens at end
of #include directive". It built anyway, which is exactly why the warning was
read rather than dismissed.

Not exercised on hardware. Retention figures are arithmetic from the record
size, not measurement.
