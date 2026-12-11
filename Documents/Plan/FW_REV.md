# Firmware revision, one answer

Branch: `plc/fw-rev`, cut from `maurice`.
One new file pair, one log line, one source list entry.

## What was wrong

The number already came from one macro, `SOFTREV` in `main/define.h`. Three
places read it:

- `main/pro_info.c` stamps it into the image header as two bytes.
- `main/modbus.c` publishes the two bytes in registers 4 and 5.
- `main/app_main.c` prints it in the boot line.

So the number could not disagree with itself. The problem was the other half of
the question. Nothing on the unit could say which build produced that number. A
board runs, reports 69.09, and no one can say if it is the commit from Monday or
the one from Friday with one line changed. We hit exactly that at 192.168.0.194,
where the board reported 0.0 and we had to prove from the image bytes what was
on it.

## What this branch adds

`main/fw_rev.c` and `main/fw_rev.h`, two small calls:

- `fw_rev_text()` gives `69.09`, the form the registers and T3000 show.
- `fw_rev_full()` gives `69.09 f0d6578-dirty`, the number plus the build string
  that the linker writes into the application descriptor.

The boot line now prints `fw_rev_full()` instead of the bare number. The line
still fits the existing 100 byte buffer, and the copy is bounded.

## What this branch does not change

- No change to `SOFTREV`, to the register map, or to the image header. The
  header still derives its two bytes from the same macro in `pro_info.c`.
- No change to any read or write path.
- No HTTP. The next branch, `plc/hub-status`, calls the same two functions.

## Why it is separate

It is an identity change, not a behaviour change. It gives every later test a
way to state the build it ran, which is why it comes before the driver work.

## Test

1. Build, flash, boot. The first line must read `app 69.09 <build>, mini_type N`.
   `<build>` must match `git describe` for the tree that was built.
2. Read registers 4 and 5 over Modbus. They must give the same number that the
   line printed.
3. Change one line, rebuild, boot. The number stays, the build string changes.
