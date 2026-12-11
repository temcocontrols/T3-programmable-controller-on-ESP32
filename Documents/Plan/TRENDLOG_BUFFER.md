# Trendlog read buffer

Branch: `plc/trendlog-buffer`, cut from `plc/trendlog-lock`.

It is cut from the lock branch, not from `maurice`, because both change the same
function. Cut from `maurice` they would conflict on the same lines. Land the lock
first, then this one, and the merge is clean.

## The problem

`read_trendlog(page, seg)` writes into one global array,
`read_mon_point_buf_from_flash`, declared in `user_data.h`. Today the hub binder
is the only caller, so one buffer is enough. The moment a second reader asks -
Modbus history, a second HTTP worker, a future uplink - the two overwrite each
other's records and neither reports an error. The data is wrong, quietly.

A shared buffer is also why the reader and the writer had to share a lock for
longer than the read itself.

## The change

- New call `read_trendlog_bytes(page, seg, dst, dst_len)`. The caller passes
  the room. The record count per segment comes from the type size, not from a
  byte count typed in by hand: 25 records for segments 0 to 9, 6 for the tail.
- It rejects a null buffer, a bad segment number, and a buffer that is too small,
  so a mistake is a return code, not a memory overwrite.
- `read_trendlog()` stays as a three line wrapper over the new call, still using
  the old global. Nothing that calls it today changes.
- `hub_api_bind.c` now reads into a 400 byte buffer on its own stack and drops
  the extern declaration, so it includes `flash.h` like every other user.
- `flash.h` gains both prototypes, so the signature lives in one place.

## What this branch does not change

- No change to the ring, the page count, the record size or the address.
- No change to `save_trendlog()`.
- No change to what Modbus or BACnet see.

## Test

1. Read the same page and segment through both calls. The records must be equal.
2. Call the new one with a small buffer. It must return `ESP_ERR_INVALID_SIZE`
   and must not write.
3. Run the both paths checker from `plc/point-model`. Values must still match
   Modbus, and two HTTP readers at the same time must both get full records.
