# Trendlog depth - 64 times the history on the flash already fitted

Branch: `plc/trendlog-depth`, cut from `maurice` (f0d6578).

## The problem this closes

The hub stored 16 pages of 4 KB inside the `storage` partition: 4096 records
for the whole panel. With 8 points logging once a minute that is 8.5 hours of
history, and the CM5's Influx database held weeks. Any site that charts a week
in Grafana keeps the CM5 for that reason alone.

The flash is 32 MB. The shipping partition table used 9.5 MB of it. History was
short because of a 2019 layout, not because of a hardware limit.

## What changed

| File | Change |
| --- | --- |
| `temco_partitions.csv` | new `trendlog` data partition, 4 MB at 0x980000 |
| `main/flash.c` | store resolves its partition at runtime, page count from size, page index of first-record times, range query |
| `main/flash.h` | `trendlog_page_count()`, `trendlog_pages_for_range()` |
| `main/HUB_Module/hub_api_bind.c` | history reads only the pages that can hold the window, under a mutex |

## Depth, measured

| | pages | records | 8 points at 60 s | 64 points at 60 s |
| --- | --- | --- | --- | --- |
| before | 16 | 4,096 | 8.5 hours | 1.1 hours |
| after | 1,024 | 262,144 | 22.8 days | 2.8 days |

No new setting. The record interval is still whatever T3000 already writes; the
store simply stops overwriting so soon. Wear improves as well: 4 MB spread over
1024 sectors instead of 16.

## Two layouts, one image

The store looks for a data partition labelled `trendlog` at boot:

- **found** - the whole ring uses it, 1024 pages.
- **not found** - the unit keeps the 64 KB window inside `storage` at 0x10000,
  16 pages, exactly as before.

So an app-only OTA onto a unit with the old table still boots and still logs.
The new partition appears only after a full flash that writes the partition
table. Records do not move between layouts: a unit that switches tables starts
a fresh history and leaves the old 64 KB unread.

## Why a page index

Walking 1024 pages to answer a one-hour query would be 64 times the work of the
old store. Each page keeps its first record's time in a 4 KB RAM index, built
once after boot by reading 1024 page heads (16 bytes each), then kept current
as pages are written. A window query sorts the live pages by head time - the
ring is already two ascending runs, so the sort is near-linear - and returns
only the pages whose span can overlap `[t_from, t_to]`. The page that straddles
the start of the window is included, so the first sample is not lost.

`/api/v1/query_range` and the panel chart therefore cost about the same as
before, with 64 times the data behind them.

## Concurrency

The trendlog reader keeps one page in a shared buffer, and the page list is
reused between calls. Two consumers read it now: the HTTP range handler and the
panel chart. `hub_api_bind.c` takes a mutex for the length of a read, with a two
second timeout, so the two cannot interleave into the shared buffer. Before this
branch that race existed between any two HTTP readers; the chart made it real.

## Bench test

1. Flash the full image, including the partition table.
2. Console should print `trendlog: 1024 pages of 4096 B, own partition layout`.
3. Let a point log for an hour.
4. `GET /api/v1/query_range?point=AI1&from=<now-3600>` returns the hour.
5. Let it run past 4096 records; history no longer wraps at 8 hours.

If the console says `legacy storage window`, the partition table did not reach
the flash - the image was installed as an app update only.

## Build proof

`cmake` reconfigure and `ninja all` exit 0. `temco_app.bin` 3,467,040 bytes.
Partition table read back from the built `partition-table.bin`:

```
screen_data,data,spiffs,0x780000,2M,
trendlog,data,spiffs,0x980000,4M,
```

No warnings from the changed code. The pre-existing warnings left in `flash.c`
(lines 151 and 2089-2091) are in other functions.

Known unrelated warning: this tree's `ota_0` is 1 MB and the app is 3.47 MB, so
`check_sizes.py` reports the overflow. That layout is for the factory image; the
shipping table uses `factory` at 0x20000 with 6 MB.
