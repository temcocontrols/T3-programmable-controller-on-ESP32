# Trendlog page lock

Branch: `plc/trendlog-lock`, cut from `maurice`.
One file changes: `main/flash.c`. One mutex is added. Nothing else moves.

## The defect

The 2021 trendlog ring uses 16 pages of 4 KB in the `storage` partition.
`TRENDLOG_ADDR` is `0x10000` and `MAX_TREND_PAGE` is 16.

- `save_trendlog()` runs in the monitor task. It erases one page, then writes
  that page. Erase and write are two separate calls.
- `read_trendlog()` used to have no other caller. The hub API is now a second
  caller, and it runs in the HTTP task.

There is no lock, no critical section and no version counter between the two.
Erase takes milliseconds. A read that lands inside that window returns blank or
mixed records, and the caller has no way to know.

Both callers are correct on their own. The defect only appears when they run at
the same time, which is exactly what the point model introduces.

## The change

One mutex, `trendlog_lock`:

1. Created once in `Flash_Inital()`, guarded by a `NULL` test. `app_main()`
   calls that function at line 1984, before the monitor task and before the HTTP
   server. The other three call sites are config paths on the same task.
2. `save_trendlog()` takes it before the erase and gives it after the page
   counter is saved. Both error returns give it back.
3. `read_trendlog()` takes it for the partition read and gives it before it
   returns. Wait time is 2 s; on timeout it returns `ESP_ERR_TIMEOUT` instead of
   handing back a page that is mid-erase. The hub skips that segment.

If the mutex cannot be created, or a caller runs before `Flash_Inital()`, both
functions run unlocked, exactly as they do today. The change cannot make a
working unit fail.

## What this branch does not change

- No change to page count, record size, `TRENDLOG_ADDR` or the ring index.
- No change to what T3000, BACnet or Modbus read. They use the same structures.
- No change to the shared read buffer `read_mon_point_buf_from_flash`. The hub
  is the only caller of `read_trendlog()`, so there is no second reader yet. A
  caller-supplied buffer is a follow-up, not a defect today.
- No change to the hub API. That is `plc/point-model`.

## Why it is a separate branch

The point model is a contract and an address layer. It adds no driver code.
This branch touches a driver that every existing consumer already loads. Mixing
the two hides the one-line cause of a hard bug inside a review of an addressing
scheme.

Merge order does not matter. Land this one before the hub API is enabled on a
site, because that is when the second reader starts.

## Test

1. Boot a unit with monitors enabled, 1 minute interval.
2. Hammer `/api/v1/query_range` for the trendlog range from 3 threads for 5
   minutes while the monitor task writes.
3. Check each returned record for a valid start time and for values that match
   the page written just before it. No blank record, no half page.
4. Read the same range with Modbus FC3 over the existing point table. Values
   must match the HTTP result.
