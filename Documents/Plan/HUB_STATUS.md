# Board status page

Branch: `plc/hub-status`, cut from `plc/fw-rev`.

Cut from `plc/fw-rev` because it calls the two functions that branch adds. Land
that one first.

## Why

There is no way to ask a board who it is with nothing but a browser. The web
server answers `/`, `/scan` and `/save`, and all three are about joining a Wi-Fi
network. On the wired path a technician has T3000, a laptop, a serial cable, and
whatever the panel shows.

That is how the unit at 192.168.0.194 cost us a day. The board answered on port
80 and on port 502, and nothing it served said product, model or revision. We
had to read the flash image bytes to prove which firmware was on it.

## What this branch adds

`GET /status` on the existing server, one JSON object:

```
{"ip":"192.168.0.194","id":1,"product":88,"hw":0,
 "mini_type":30,"ver":"69.09","app":"69.09 f0d6578-dirty"}
```

- `product`, `hw`, `mini_type` and `id` are the same values the Modbus registers
  hold. Nothing new is stored.
- `ver` and `app` come from `fw_rev.c`, so they cannot disagree with registers 4
  and 5 or with the boot line.
- `ip` is the live address when the network stack has one, and the configured
  address when it does not. A hub on the wired path has no netif entry, so it
  reports the configured value rather than 0.0.0.0.

One handler, one registration. `max_uri_handlers` is already 8 and we use 4.

## What this branch does not change

- No write path, no new storage, no new task.
- No change to `/`, `/scan` or `/save`.
- No authentication. This is read only identity on the setup network, the same
  exposure as the setup page that is already there.

## Test

1. Open `http://<unit>/status`. Every field must be present.
2. Compare `ver` with registers 4 and 5, and with the first line of the boot log.
3. Change one source line, rebuild, flash. `ver` stays, `app` changes.
4. Pull the network cable on a wired unit. `ip` must show the configured address,
   not 0.0.0.0, and the call must still return.
