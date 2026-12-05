# PLC Point Model - feature 1

Contract for the hub HTTP surface. The hub must address the PLC data that already
exists. It must not create a second store. Modbus, BACnet, T3000 and the local
screens keep their own paths to the same data and must keep working.

Branch: `plc/point-model`, cut from `maurice`.

Name: "point model" rather than "structures". The thing we build is an address
scheme over the existing C structures. A name with the word structures in it
reads as if we added new ones, which is the opposite of the rule below.

## Rule

Read only. No writes, no commands, no new partition, no new flash record, no
migration. Every value the hub reports comes from a structure that another
consumer already reads.

## Structures in scope

| Data | Structure | Where | Consumer today |
| --- | --- | --- | --- |
| Analog and digital inputs | `Str_in_point inputs[]` | `main/user_data.h` | Modbus map, BACnet AI/BI, screens |
| Analog and digital outputs | `Str_out_point outputs[]` | `main/user_data.h` | Modbus map, BACnet AO/BO, screens |
| Analog and digital variables | `Str_var vars[]` | `main/user_data.h` | Modbus map, BACnet AV/BV |
| History record | `Str_mon_element`, 16 bytes | `main/ud_str.h:669` | BACnet trend log |

The point walker today is `walk_points()` at `main/HUB_Module/hub_api_bind.c:125`.
It walks `inputs[]`, `outputs[]` and `vars[]` in place. It copies nothing.

## Addressing

A point is a pair: kind plus number.

- `AI`, `AO`, `AV` for analog. `BI`, `BO`, `BV` for digital.
- The number is a counter per kind, driven by `digital_analog`, not by the array
  index. An empty `description` consumes a number and publishes nothing.

Example: `AI1`, `BO3`, `AV5`.

## Trendlog, existing since 2021

- Writer: `save_trendlog()` at `main/flash.c:2266`, called from the monitor task
  at `temco_bacnet/private/user_data.c:3823` and `:4044`.
- Reader: `read_trendlog(page, seg)` at `main/flash.c:2310`.
- Placement: partition `storage`, offset `TRENDLOG_ADDR` 0x10000.
- Shape: ring, `current_page % MAX_TREND_PAGE`, `MAX_TREND_PAGE` 16.
- Size: 16 pages x 4096 bytes = 64 KB.
- Records: 25 records per 400 byte segment, 10 segments per page, about 4000
  records in total. At one sample per minute on 16 points that is about 4 hours.

The hub reads this ring. It does not extend it. Longer history is feature 2.

## Dependency, kept in its own branch

This branch is the contract only. It adds no C code and changes no driver.

The one real defect in the read path lives on its own branch,
`plc/trendlog-lock`, because it touches a driver that both consumers
already use:

- `save_trendlog()` runs in the monitor task. It erases a page, then writes it.
- `read_trendlog()` now also runs in the HTTP task.
- `flash.c` has no lock between them, so a read can land inside an erase and
  return one blank or partial record.

That branch adds one mutex and nothing else. This branch merges without it, and
the two can land in either order. The lock must be present before the hub API is
enabled on a site.

The shared buffer `read_mon_point_buf_from_flash` stays as it is. The hub is the
only caller of `read_trendlog()`, so there is no second reader to race with. A
second reader is a follow-up, not a defect today.

## Test that proves both paths still work

`scripts/check_plc_point_model.py`. It reads one Modbus block from a sub device
twice: once while the hub API is idle, once while a history request is running.
The values must match, with no timeout and no exception.

## Out of scope

- Growing the trendlog store. That is feature 2.
- Writes from the hub. Never.
- Vendor or identity checks. That is a separate branch.
