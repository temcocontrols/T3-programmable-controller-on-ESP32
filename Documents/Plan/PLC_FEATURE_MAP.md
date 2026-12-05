# PLC feature map

Purpose of this page: one place that says what each `plc/` branch is for, in
merge order, smallest first. Each branch is cut from `maurice`, holds one commit,
and carries one page that says why it exists.

## Done

1. `plc/trendlog-lock`. One mutex in `main/flash.c`. The writer erases a page
   before it writes; the reader now also runs from the HTTP task. Without the
   lock a read can return a page that is mid erase. It changes no stored layout.
   Compiles for esp32s3 with no new warnings.

2. `plc/point-model`. The read only contract. Addresses come from the tables the
   unit already walks: inputs, outputs, vars, then the 2021 trendlog ring. No
   second store, no writes, no change to Modbus, BACnet, T3000 or the local
   screens. Holds a contract page and a both paths checker.

## Next, small

3. `plc/fw-rev`. Make the running image identify itself. One place decides the
   version number. The registers, the web page and the log all report that one
   value. Today a unit can report 0.0 while it runs our own code, and no one can
   name the build on the board.

4. `plc/trendlog-buffer`. Remove the single shared read buffer, so two readers
   cannot overwrite each other. No change for users. It removes a trap before the
   next reader arrives.

5. `plc/hub-status`. Add product, mini type and firmware revision to the existing
   `/status` page. This is the field fix for the case at 192.168.0.194, where the
   PC could not name the board.

6. `plc/senml-gate`. The SenML uplink already waits for a site identity. Make
   that gate explicit and testable, so no site can switch it on without one.

## Next, medium

7. `plc/point-query`. The HTTP read surface: values and history over the model in
   item 2. The both paths checker is the gate.

8. `plc/trendlog-store`. Ring size. 16 pages of 4 KB is about 4 hours at 16
   points per minute. This branch needs a number before it is written.

9. `plc/net-watchdog`. Link recovery when the wired path and the modem path
   disagree about who is up.

## Decisions

- 2026-12-05. Vendor guard deferred. It is not materially important, and our
  images will keep the Temco vendor id. Do not clear it. No branch.
- 2026-12-05. Flash lock and point model stay in two separate branches. The point
  model adds no driver code, so a reviewer must not read a driver bug inside an
  addressing change.
- Open. Ring size for `plc/trendlog-store`. Needs a decision from Maurice.

## Merge order

The lock must be on the unit before any site enables the hub read surface,
because that is the point where the second reader starts. Otherwise the order of
these branches does not matter, and each one merges on its own.
