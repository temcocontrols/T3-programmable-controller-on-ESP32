# A Grafana dashboard that imports without editing

Branch `plc/grafana-dashboard`. One commit. Cut from `plc/history-window`.

## Why

The CM5 box ran Grafana against the PLC Group portal. On the hub, the read
surface is already Prometheus and the endpoints already answer, but a customer
who installs Grafana gets an empty screen and has to build panels by hand. This
branch ships the panel file so that step is one import.

## What is in the file

`Documents/Grafana/t3-hub-points.json`, four panels and one variable:

| Panel | Query | Purpose |
| --- | --- | --- |
| Points over time | `{point=~"$point"}` | line chart of the selected points |
| Now | same, instant | last value per point |
| Hub scrape | `up{job="t3-hub"}` | red when the hub stops answering |
| Points reporting | `count({__name__=~"t3_.*"})` | how many points the hub published |

The `Point` variable is a query variable over `label_values({__name__=~"t3_.*"}, point)`,
so it lists what the hub actually has, not a list we maintain by hand. `All` is
the default and multi-select is on.

The file carries an `__inputs` block, so Grafana asks which Prometheus
datasource to use on import. Nothing needs editing after that.

## Scrape configuration

The hub answers `/metrics` on port 80, anonymously and read only. A scrape job
like this is enough:

```yaml
scrape_configs:
  - job_name: t3-hub
    scrape_interval: 15s
    static_configs:
      - targets: ["192.168.0.144"]
```

The job name matters: the `Hub scrape` panel asks for `job="t3-hub"`.

## What this does not do

* No history depth of its own. Prometheus holds what it is told to hold, and
  `/api/v1/query_range` serves the flash ring. Long history on the box itself is
  the SD storage branch.
* No panel from the old portal is copied. The three CM5 dashboards reduce to six
  query shapes and only the point shapes are covered here; any panel that needed
  a GROUP BY over time is served by Prometheus, not by the hub.
* No authentication. The endpoints are anonymous read only today, which is an
  open question recorded in the parity doc.

## Test

The JSON parses (`ConvertFrom-Json`: 4 panels, 1 variable). It has not been
imported into a live Grafana yet, because no Prometheus is scraping a hub on
this bench. Import check on a real instance is the next step, and the failure
mode is a refused query, not a crash.
