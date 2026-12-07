# plc/api-attach - one HTTP server, one origin

## The defect

This firmware had two HTTP servers competing for port 80.

- `wifi_web_server.c` starts httpd in `wifi_web_server_start()`, which runs from
  `wifi.c` when the station connects.
- `hub_api_prom.c` started its own httpd in `hub_api_start()`, which runs much
  earlier, from `hub_module_init()` through `hub_api_bind()`.

Boot order decided the winner. `hub_api_bind()` runs first, so the API took port
80 and the WiFi setup page lost the bind and never answered. On a build where the
order was reversed, the opposite happened and `/metrics` moved to 8080. Either
way the config page and the API were never on the same origin, and a customer
pointing Grafana at `http://<hub>/` could get the setup form instead of data.

`hub_api_attach()` existed for exactly this and was never called.

## The change

Three files, no new state, no new task.

1. `main/HUB_Module/hub_api_prom.c`
   - `hub_api_start()` no longer starts a server. It returns
     `ESP_ERR_INVALID_STATE`, which means deferred, and logs that once.
   - `hub_api_attach()` now records `s_started` and logs the port it attached to.
   - The 8080 fallback is deleted. There is no second port to fall back to.

2. `main/wifi_web_server.c`
   - `max_uri_handlers` 8 to 16. The old value was exactly this file's three
     handlers plus the API's five, with nothing left over.
   - `stack_size` 4096 to 8192, because the API builds its JSON on the httpd task.
   - After the three default handlers, `hub_api_attach(server)`.
   - Includes `HUB_Module/hub_api.h`.

3. `main/HUB_Module/hub_api_bind.c`
   - Treats `ESP_ERR_INVALID_STATE` from `hub_api_start()` as success. The four
     provider callbacks are registered before that call, so the API is ready the
     moment the server appears.

`main/HUB_Module/hub_api.h` documents the new meaning of both calls.

## What does not change

- No handler, no URL, no response body. `/metrics` and `/api/v1/*` return exactly
  what they returned before.
- No new server, no new port, no new task, no partition change.
- The point tables, the trendlog, Modbus, BACnet and the local screens are
  untouched.
- A board with no network still sends nothing, as before. The API has no separate
  life without the web server, which is the intended trade: one surface, one port.

## Merge note

`plc/hub-status` adds a fourth handler in the same file. That branch is stacked on
`plc/fw-rev`, not on this one, so the two touch the same function and must be
merged in either order with one conflict on the handler count and one on the
registration block. Both changes are additive.

## Test

On the bench, with the page and the API on one origin:

```
curl -s http://<hub>/ | head -3
curl -s http://<hub>/metrics | head
curl -s 'http://<hub>/api/v1/series' | head -c 300
curl -s -o /dev/null -w '%{http_code}\n' http://<hub>:8080/metrics
```

Expect: the setup page, a `# HELP` block, a JSON series list, and `000` on 8080
because nothing listens there any more. Then boot with the station disconnected
and confirm the log shows `hub api deferred until the web server attaches it`
followed by `hub api attached to the web server on :80` after the link comes up.

## Compile proof

Objects rebuilt on the NUC1 tree: `wifi_web_server.c.obj`, `hub_api_prom.c.obj`,
`hub_api_bind.c.obj`. All exit 0, no new warnings.
