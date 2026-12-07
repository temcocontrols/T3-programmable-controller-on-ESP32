# query_range - one series per point

Branch `plc/query-range-group`, cut from `plc/integration` (1bb5d19).

## The defect

`/api/v1/query_range` emitted one result object per trendlog record:

```
{"metric":{...},"values":[[t1,"v1"]]},{"metric":{...},"values":[[t2,"v2"]]}
```

The JSON is valid and Prometheus-shaped at the envelope level, so it passed
review. It does not plot. Grafana's Prometheus datasource keys a series by its
label set, so every one of those objects has the same identity, the last one
wins, and the graph shows a single dot. A site pointing Grafana at the hub would
conclude the history was empty.

## The fix

Collect during the single read pass, then fold before emitting:

1. `qr_collect` is the history callback. It assigns each distinct point id a
   group index and appends `{ts, value, valid, group}` to a flat array.
2. `qsort` orders the array by group, then by timestamp. Page order is already
   chronological inside the ring, but sorting makes the output independent of
   how the reader traverses pages, and it removes any dependence on the ring not
   having wrapped.
3. `qr_emit` walks the sorted array once and writes one result object per group
   with all of its samples in `values`.

## Limits

- 32 distinct points per response, 4096 samples per response.
- The sample buffer is 4096 x 12 bytes, allocated in PSRAM with a malloc
  fallback, the same policy as the response buffer. Nothing goes to internal RAM
  unless PSRAM is absent.
- On the cap the read stops early and the response carries
  `"warnings":["response truncated at 4096 samples"]`. Prometheus allows that
  field next to `data`, and a consumer that ignores it still plots what fit.
- A day of 60 second records is 1440 samples, so the cap covers a day at one
  minute and about two days at five minutes.

## Also true of this endpoint

- Empty window gives `{"result":[]}` and HTTP 200, which is what Grafana expects
  for "no data yet" rather than an error.
- No reader registered still returns the explicit
  `"errorType":"unavailable"` body, unchanged.
- `step` is accepted and ignored. The record interval is whatever the trendlog
  holds; resampling would invent data.

## Evidence

`cmake` configure exit 0, `ninja all` exit 0, `temco_app.bin` 3,513,360 bytes,
no warnings in `hub_api_prom.c`.

Not exercised on hardware. The shape was reviewed, not observed: there is no
board on the bench with this image.
