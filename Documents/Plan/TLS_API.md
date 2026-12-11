# HTTPS on the read-only API - same handlers, second port

Revision: 1. Date: 2026-12-07. Branch: `plc/api-tls`, cut from `maurice`.

## The gap

The CM5 answered on 443 with the site certificate. Our API answered on port 80
only, with a fallback to 8080 when the Wi-Fi setup page already owns 80. A
customer whose IT policy refuses cleartext HTTP could therefore not read the hub
at all: not Grafana, not a script, not a browser tab.

## What this branch adds

- `main/HUB_Module/hub_api_tls.c` and `.h`
- `main/HUB_Module/api_cert.pem` and `api_key.pem`, embedded in the image
- `esp_https_server` in the component `REQUIRES`, `EMBED_TXTFILES` in `main/CMakeLists.txt`
- `hub_api_tls_start()` in `hub_module_init()`, after `hub_api_bind()`
- this page

The listener reuses `hub_api_attach()`, which already exists for the case where
`wifi_web_server.c` owns port 80. So `/metrics` and `/api/v1/*` are registered a
second time on the TLS handle and nothing in the handler layer changed. One
implementation, two ports: the same rule that Modbus, BACnet and the screens
follow.

HTTP stays on. Removing it would break every T3000 and Grafana setup already
installed, and TLS here is an addition, not a migration.

## The certificate, stated plainly

The embedded certificate is a development default:

- RSA 2048, self-signed, `CN=temco-hub`, `O=Temco Controls`
- valid 2026-12-07 to 2036-12-04
- **the same key pair on every unit that ships with this firmware**

That encrypts the link and satisfies a port scan. It is not a managed identity
and must never be described to a customer as one. A browser will warn on first
visit, and the warning is correct.

Two later steps close this, and neither belongs in this branch:

1. Per-unit key generation at first boot, with the public certificate printed on
   the label or uploaded to the portal.
2. A site certificate chain installed by provisioning, which is what the CM5
   actually had.

## What it deliberately does not do

- No authentication. The endpoints are read-only, and that has been the open
  question since the REST branch: whether a read still needs a token. TLS does not
  answer it.
- No client certificates. A customer that wants mutual TLS needs the provisioning
  story first.
- No HTTP to HTTPS redirect. A redirect breaks plain-HTTP Grafana data sources,
  and the port is chosen by the site.

## Cost

One mbedTLS handshake per connection, about 40 KB of heap while a session is
open, plus an 8 KB server task stack. `lru_purge_enable` is on, so a browser that
opens several sockets cannot exhaust the socket pool. On this board the PSRAM
budget absorbs it; on a board without PSRAM this needs a measurement before it
ships.

## Bench check

1. Boot, then look for `hub_api_tls: hub api listening on :443`.
2. `curl -k https://<board>/metrics` must return the same body as
   `curl http://<board>/metrics`.
3. `curl -k https://<board>/api/v1/labels` must list the same label names.
4. `openssl s_client -connect <board>:443 -showcerts` must show `CN=temco-hub`
   and the expiry above.
5. Pull the cable, restore it, and read again. The handshake must recover without
   a reboot.
