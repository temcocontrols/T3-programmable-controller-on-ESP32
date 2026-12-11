# Bench bring-up

Branch `plc/bench-bringup`, cut from `plc/site-page` (3a6cacf).

## Why a script

Twenty branches are merged and nothing has run on a board. Reading a checklist
and typing curls by hand invites two failures: skipping a check because the
output looked fine, and not noticing that a check returned nothing. The script
makes every result a word on one screen and an exit code.

## Use

```
.\hub_bringup.ps1 -Hub 192.168.1.50
.\hub_bringup.ps1 -Hub 192.168.1.50 -Tls
.\hub_bringup.ps1 -Hub 192.168.1.50 -SkipModbus
```

Runs on any Windows box on the same network. PowerShell 5.1 compatible, no
modules, nothing to install. Every check is a read; the script changes nothing
on the hub. Exit code is the number of failed checks.

## What it checks

| Check | Proves |
| --- | --- |
| `/status` answers | the web server is up and the point tables loaded |
| firmware revision present | `fw_rev` reaches the status surface |
| `/status` advertises the page | `ui:/hub` is there, so a technician can find the page |
| `/hub` serves the dashboard | the embedded page is in the image and is the right page |
| `/api/v1/points` lists points | the point source registered, and every point has an id |
| `/api/v1/query` returns a vector | the instant path works, and is not empty |
| `/api/v1/labels` answers | Grafana's dashboard load does not 404 |
| `/metrics` exposes `t3_` series | the scrape path works |
| `query_range` folds records into one series | the defect fixed in `plc/query-range-group` has not come back |
| TLS on 443 | the second server answers and the certificate is readable |
| Modbus registers 0 to 7 | the site's own equipment can talk to the unit |
| WireGuard state in 2210 and 2211 | the status registers answer |

`query_range` is checked for one series per point, at least two samples, and
non-decreasing timestamps. A unit whose trendlog is empty returns SKIP rather
than FAIL, so a fresh board does not look broken.

## Not checked, do by hand

- **SNMP trap.** Send one from a manager to UDP 162 and read the hub log. There
  is no way to confirm receipt over HTTP without adding a counter, and adding a
  counter to test a test is not worth it.
- **Screens.** Look at the panel: PLC home with four live tiles, PLC energy with
  the trend chart, and the hub status screen.
- **Trendlog depth.** Only meaningful on a unit that has run for weeks. Query 30
  days and confirm the first sample is older than a day; a fresh unit cannot
  show this.

## Evidence that the script itself works

Tested against a mock of the hub HTTP surface (`C:\Temp\bench_test\hub_mock.py`)
whose payloads are copied from the firmware source, in three modes:

**Healthy** - 10 pass, 0 fail, exit 0.

**Old single-sample emitter** - the defect this session fixed, replayed:

```
query_range folds records into one series FAIL
  AI1: 5 series, expected one; AI2: 5 series, expected one
9 pass, 1 fail, 0 skip
exit=1
```

**No point source, blank status, wrong page** - 6 fail, exit 6, and the history
check reports SKIP with the reason instead of passing silently.

The first draft of the script passed `/api/v1/query` when it returned an empty
vector, and skipped the history check without saying so. Both were found by
running the broken mock. They are fixed here.

## Order of work

1. Flash a full image, not an app-only update: the 4 MB trendlog partition comes
   with the partition table.
2. Run the script. Fix what fails before anything else.
3. Do the three manual checks.
4. Leave the unit recording overnight, then run the script again the next day:
   `query_range` should now report real samples instead of SKIP.
