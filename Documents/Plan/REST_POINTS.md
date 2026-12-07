# plc/rest-points - a point list a person can read, and a page that may fetch it

## Why

The read-only API speaks Prometheus. That is the right shape for Grafana and the
wrong shape for every other consumer. Three of them matter now:

- the screen editor needs a list of point ids to offer as a picker,
- a customer's own page needs id, unit and current value in one reply,
- anyone testing on a bench wants one curl that shows the point table.

`/api/v1/series` is close but carries only `__name__`, `point` and `unit`, and
`/api/v1/query` answers one id at a time in Prometheus vector form.

## Change

One file, `main/HUB_Module/hub_api_prom.c`.

1. `GET /api/v1/points` returns every live point as plain JSON:

```
{"status":"success","data":[
  {"id":"AI1","name":"t3_ai1","unit":"degC","valid":true,"ts":1765000000,"value":"21.5"},
  ...
]}
```

`id` is the native T3000 identity and is the same string that appears in the
`point` label. `name` is the Prometheus-sanitised form, included so a consumer can
go straight to `/api/v1/query` without repeating our sanitising rules. Same
walker, same order, same values as `/metrics`.

2. `Access-Control-Allow-Origin: *` on all six GET handlers. GET without custom
   headers is a simple request, so no preflight and no OPTIONS handler is needed.
   This is what lets a customer page or the editor's own UI call the API from a
   different origin.

## What does not change

- No new store, no writes, no authentication. Read-only stays read-only.
- Existing bodies: `/metrics`, `/api/v1/query`, `query_range`, `labels`, `series`
  return byte-identical content; the only addition is the CORS header.
- The point tables, the trendlog, Modbus, BACnet and the screens are untouched.

## What is deliberately not here

Descriptions, point types and ranges. `hub_api_point_t` has id, name, unit, value,
valid and ts, and nothing else. Adding `description` and a type means extending
that struct and filling it from the point tables in `hub_api_bind.c`, which is a
contract change, not a handler. Kept separate so this branch stays a pure
addition. Note it in the map as the next candidate for the picker to get labels
worth showing.

## Merge note

Stacked on `plc/api-attach`, because the handler count in `wifi_web_server.c` is
what makes the sixth URI fit. Merging this before `api-attach` would register a
handler that no server owns.

## Test

```
curl -s 'http://<hub>/api/v1/points' | head -c 400
curl -s -D - -o /dev/null 'http://<hub>/api/v1/points' | findstr /i access-control
curl -s 'http://<hub>/api/v1/query?query=t3_ai1'
```

Expect: a JSON array whose first `id` matches the first `# HELP` line from
`/metrics`, one `Access-Control-Allow-Origin: *` header, and a vector whose value
equals the `value` field for the same id.

## Compile proof

`hub_api_prom.c.obj` rebuilt on the NUC1 tree, exit 0, no new warnings.
