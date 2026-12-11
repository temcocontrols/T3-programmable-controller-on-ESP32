# History depth from the T3000 settings, not from a second setting

Branch `plc/history-window`. One commit. Cut from `plc/screen-points`.

## The rule this branch enforces

There is one place a customer sets history: the T3000 monitor table. The hub
reads it. It does not keep its own days, its own interval, or its own default,
because two settings that can disagree will eventually disagree, and then the
panel, T3000 and Grafana will show different history for the same point.

## What the settings already contain

Each of the twelve monitors in `monitors[]` (ud_str.h `Str_monitor_point`) holds:

| Field | Meaning |
| --- | --- |
| `second_interval_time`, `minute_interval_time`, `hour_interval_time` | sample interval |
| `max_time` | length of the record: high 2 bits unit (01 min, 10 hour, 11 day), low 6 bits count |
| `num_inputs` | how many points that monitor logs |
| `status` | 0 off, 1 on |
| `inputs[]` | the points themselves |

So the answer to "how many days do we keep" is not a new number to invent. It is
`max_time` on the monitor the customer already configured.

## What this adds

* `main/HUB_Module/hub_history_window.c/.h`: `hub_history_window_get()` turns
  those bytes into seconds and returns, for the monitors that are on, the finest
  interval, the longest requested depth, the point count, and the window the
  existing flash ring can actually hold for one point.
* `hub_module.c`: one call at boot that logs the two numbers and the gap.

The flash ring holds 4096 records shared by every logged point, so a device that
logs 16 points every minute keeps about four hours. If the settings ask for seven
days, the boot log says so in one line:

```
W hub_hist: settings ask 168 h, flash holds 4 h: 164 h short
```

That line is the justification for the SD storage branch that follows. It is also
the measurement a reviewer can check against the panel, without a new setting
existing anywhere.

## What it deliberately does not do

* No NVS key, no web field, no default of its own.
* No write to the monitor table. Reading only.
* No change to the flash ring, its size or its layout.

## Merge story

Two new files, one line in `CMakeLists.txt`, one include and one call in
`hub_module.c`. A reviewer can read it in a minute and does not need to know
anything about HTTP, screens or Modbus.

## Test

Compile proof on NUC1, ESP-IDF v5.5.5: `hub_history_window.c` and `hub_module.c`
build clean. Not yet run on a board. On a board, set a monitor to one minute with
`max_time` in days and read the boot log.
