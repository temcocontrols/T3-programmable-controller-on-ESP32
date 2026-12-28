# T3 remote access: WireGuard punch and the DigitalOcean control server

Status: design note for review. AI generated, not reviewed by any human.
Audience: Bhavik, firmware
Date: 2026-12-22, committed 2026-12-28
Prepared by: Temco AI helper for Maurice
Related: Documents/Plan/HUB_PROTOCOLS_WIREGUARD_MQTT_SNMP.md (WireGuard phase of the hub firmware)

---

## 1. Purpose

A building owner must reach their own controller from outside, usually one building
at a time. One "system" can be a whole BACnet internetwork, several subnets with a
BBMD. The site is behind a firewall we do not control, and the site has no public
address we can forward.

This note covers:

- what already exists in the repository,
- the transport model that fits an ESP32,
- what hole punching can and cannot do,
- what the DigitalOcean server must run,
- the defects to fix in `WireGuard_App.c`,
- the tests that decide whether it works.

---

## 2. What the repository already has

Checked on 2026-12-22.

| Branch | Target | Flash | Transport code |
| --- | --- | --- | --- |
| `master` | `esp32` | 16 MB | none |
| `Bhavik-Wireguard` | `esp32` | 16 MB | `components/esp_wireguard` + `main/WireGuard_App` |
| `maurice` | `esp32s3` | 32 MB, PSRAM, `SPIRAM_USE_MALLOC` | same component, larger app, guides in `Documents/Guides` |
| `chelsea` | `esp32` | 16 MB | driver and I2C work, no transport |

Conclusions:

1. The transport already fits. The `maurice` build runs BACnet, Modbus, the web
   server, MQTT over TLS, and WireGuard at the same time on the S3 part.
   The question "can it fit" is answered by that build.
2. `Bhavik-Wireguard` holds the ESP32 port with keys and peer address set through
   Modbus registers. This is the starting point for the work below.
3. The punch primitives already exist in the component:
   - `wireguardif_update_endpoint(netif, peer_index, ip, port)` changes the peer
     path without rebuilding the interface.
   - `wireguardif_peer_is_up(netif, peer_index, &ip, &port)` returns the peer
     address that traffic actually arrives from.
   - `persistent_keepalive = 25` is already set in both app files.

What is missing is only the coordination service. No new crypto, no new stack.

---

## 3. The model: the device is the BACnet anchor

Every Temco site uses `192.168.0.x`. Never route site LANs into a shared tunnel.
Subnets collide.

Instead:

- The controller runs BBMD server mode (`BBMD_EN = 2`) and owns a unique BACnet
  network number for the building.
- The controller's tunnel address is the BACnet address the client talks to.
- The client registers as a Foreign Device to that address on UDP 47808.
- The device forwards the broadcast to its own LAN and to the other BBMDs in its
  BDT.

Result: the tunnel carries one IP address per site, not a subnet per site.
No subnet collision. No site route table. BACnet discovery reaches the whole
internetwork through the BDT, exactly as the standard intends.

Consequence for the server: each device needs only its own `/32`. Do not accept
`0.0.0.0/0` from a device, and do not accept site subnets.

---

## 4. Transport: relay first, punch second

WireGuard runs as an lwIP netif on the device. BACnet keeps using its normal
socket, and the netif encrypts. This is why the device side is cheap.

Two paths, in this order:

1. **Hub path, always available.** The device dials out to the control server and
   keeps a tunnel open with a 25 s keepalive. The client also connects to the
   server. The server forwards between them. Works behind every firewall that
   allows outbound UDP, and still works when one side is a symmetric NAT.
2. **Direct path, an optimisation.** When both NATs allow it, the server tells each
   side the other's mapped address and both switch to it. Saves a hop and relay
   bandwidth. Never the only path.

### 4.3 The TLS 443 path: required for China and hardened IT

Two environments will not accept a plain WireGuard UDP tunnel, and they are not
corner cases:

- **Mainland China.** Outbound UDP is throttled or blocked, and the WireGuard
  handshake is a fixed, recognisable pattern that gets flagged quickly. A tunnel on
  UDP 51820 is not a reliable answer there, and a US droplet is often unreachable
  at all.
- **Heavy corporate IT.** A firewall that allows only HTTPS, inspects TLS, or forces
  an authenticated proxy will drop both the punch and the UDP hub.

For those sites the path is TCP 443 with real TLS to a real named domain, so the
traffic looks like the web traffic the site already permits.

| Item | Rule |
| --- | --- |
| Transport | TLS 1.3 on TCP 443, HTTP/2 or WebSocket, real certificate, real domain |
| Framing | BACnet UDP frames carried inside the TLS stream, MTU 1280 |
| Proxy | support CONNECT through an authenticated proxy; many sites need it |
| Relay placement | DigitalOcean Singapore, `sgp1`, is the hub for China; US regions are not |
| Fallback order | TLS 443 first for China and locked sites; UDP hub and punch for everyone else |

DigitalOcean is the hub, in the Singapore region. Use `sgp1` for Chinese sites and
keep the US regions for North America. What fails in China is UDP, not the host,
so the device still tries 443 first there.

The cost of this path is real: it is a userspace tunnel, so BACnet no longer
travels through a netif and the UDP socket path needs a shim. That work is
unavoidable if China or locked sites are in scope. It is the one part of this
design that cannot be made cheap.

### 4.4 Why we do not port SoftEther's protocol

SoftEther is often described as "it does the punch, so either side can be behind
NAT". That is true in effect, but the mechanism is not a punch:

- The client opens an **outbound SSL session on TCP 443**, and it supports an
  authenticated HTTP proxy.
- When the server itself sits behind a NAT, SoftEther uses a **relay**, not a
  direct peer path.
- There is no ICE-style exchange between two peers. The relay carries the traffic.

That is why it passes so many firewalls, and it is the same practical result as
the 443 path in 4.3. The difference is weight: SoftEther carries Ethernet frames
and its own framing on top of SSL, so it is a full stack, not a small client.

No ESP32 implementation of that protocol exists. Porting it means porting a layer 2
stack and a proprietary framing layer onto a part that already carries BACnet,
Modbus, a web server, MQTT over TLS, and WireGuard. That is not a firmware task we
can take on, and it would not fit beside the rest.

So the note keeps SoftEther where it belongs: office and staff access, on a Linux
host. The device gets a thin TLS 443 client that produces the same result, with
BACnet UDP frames inside the stream and a few hundred lines of code.

If a site already runs SoftEther on a small Linux box, that box can carry the
device's BBMD traffic today, before any firmware work. That is a cheap way to
prove the customer experience, not a permanent design.

---

## 5. What hole punching can and cannot do

This is the part most write-ups get wrong, so state it plainly.

A NAT mapping is tied to the destination. The device's keepalive to the server
creates mapping M1, valid only for traffic to the server. When the device sends to
the client's mapped address, the NAT creates a **second** mapping, M2, usually with
a different external port. The client's packets arrive at M1, which only accepts
traffic from the server. They are dropped.

So the outcome depends on the NAT type:

| Site NAT | Direct path | Notes |
| --- | --- | --- |
| Full cone, endpoint independent | works | same external port for any destination |
| Restricted cone | usually works | needs both sides to send first, within a few seconds |
| Port restricted cone | sometimes | timing window is short |
| Symmetric | fails | a new external port per destination |
| UDP blocked, HTTPS only | fails | fall back to the 443 relay, a separate project |

Practical rule: expect direct on home and small-office broadband and behind many
consumer routers. Expect the hub path on hotel, mobile, and corporate networks.
Both must work from day one, because you cannot tell the customer which one they
have.

Punch sequence:

1. Device connects to the server, keepalive 25 s. Server records the device's
   mapped address from the last received packet.
2. Client logs in, gets a session token and a WireGuard config, connects to the
   server. Server records the client's mapped address.
3. Client asks for a direct path. Server returns the device's mapped address, and
   gives the client's mapped address to the device over the device's control
   channel, an HTTPS GET polled every 30 s.
4. Both call `wireguardif_update_endpoint` with the other's address and send a
   handshake initiation within about 2 s of each other.
5. If the handshake completes, keep the direct endpoint. If not, revert to the
   server endpoint after 10 s and continue on the hub path.
6. Always keep the server endpoint as a fallback. A path that dies must not kill
   the session.

Timeouts to use:

- keepalive 25 s, both sides,
- punch attempt window 10 s, three attempts,
- path switch cooldown 60 s, so a bad NAT does not thrash,
- BACnet FDT TTL stays 600 s, unchanged by any of this.

---

## 6. The DigitalOcean server

Bhavik currently has a droplet with WireGuard only. It needs three roles, and
they should be three units, not one root process.

### 6.1 Sizing and region

| Stage | Droplet | Cost | Capacity |
| --- | --- | --- | --- |
| Pilot, 1 to 10 sites | 1 vCPU, 1 GB | about $6 per month | comfortable |
| 50 sites, direct paths common | 2 vCPU, 2 GB | about $18 per month | comfortable |
| Relay-heavy, 100+ sites | 2 vCPU, 4 GB | about $24 per month | measure first |

Region: `sgp1` for Chinese sites, `sfo3` or `nyc3` for North America, `fra1` for
Europe. One region per customer group is enough, and one droplet can serve more than
one region only if latency allows it.

Latency through the hub adds one hop, usually 10 to 40 ms, which is invisible for
BACnet point reads.

Bandwidth: a device idles at a few kbit/s. 100 devices is tens of GB per month,
inside the included transfer. Relay traffic is the only real cost, and the direct
path exists to reduce it.

### 6.2 Network rules

| Port | Proto | Purpose | Who may reach it |
| --- | --- | --- | --- |
| 51820 | UDP | WireGuard hub | any device, any client |
| 443 | TCP | session API and 443 relay | any, token required |
| 80 | TCP | ACME only | any, redirect to 443 |
| 22 | TCP | admin, move it if you like | your address only |

Rules:

- UFW default deny inbound. DigitalOcean Cloud Firewall as a second layer.
- **Never open 47808.** Not on the droplet, not on the device. BBMD registration is
  unauthenticated, so a public BACnet port is an open write path to the building.
- Do not put the office SoftEther on this droplet. Different roles, different
  machines.

### 6.3 WireGuard hub

- `wg-quick`, one interface, hub address `10.66.0.1/24`.
- One peer per device. `AllowedIPs` is the device `/32` only.
- Device side: `AllowedIPs = 10.66.0.1/32`. Narrow on purpose, so a stolen device
  cannot route traffic anywhere else.
- Peer config written by a small script from a token table. Never edit by hand.
- Key rotation on removal, not on suspicion.

### 6.4 Session service

Small HTTPS service on 443, a few hundred lines is enough:

- `POST /v1/device/hello` with a device token: returns the hub address and the
  device's observed address and port.
- `GET /v1/device/pending`: returns a client candidate, if any.
- `POST /v1/session` with a customer login: checks the customer is allowed that
  site, then returns a short-lived WireGuard config, 1 hour by default.
- `POST /v1/session/direct`: returns the peer candidate pair.

Storage: SQLite. One table of devices and tokens, one of sessions, one of audit
events. No customer data beyond the site name.

Auth: per-device token, per-customer login, session key expires. Add a per-token
rate limit; 443 attracts scanners.

### 6.5 Operating the droplet

- Ubuntu LTS, key-only SSH, no root login, a deploy user with sudo.
- `unattended-upgrades` on, `chrony` for time, because TLS needs correct time.
- Let's Encrypt certificate for the API name. Renewal by timer.
- `fail2ban` for SSH and the API.
- Nightly `sqlite3 .backup` to object storage, plus a weekly droplet snapshot.
  A single droplet with a single copy of the token table is one accident away from
  a fleet-wide key rotation.
- Monitoring: an external probe from a second small VM, alerting on the API and the
  hub port. Measure the number of peers with a handshake in the last 3 minutes.
- Log rotation, and one alert when a device has been silent for 10 minutes.

### 6.6 Cost

| Item | Monthly |
| --- | --- |
| Droplet | $6 to $24 |
| Backups and snapshots | $1 to $5 |
| Domain and certificate | a few dollars per year |
| Total | **under $30** |

No per-seat fee, no per-device licence. This is the whole reason to build rather
than rent a commercial mesh.

---

## 7. Defects to fix in `WireGuard_App.c`

Found while reading both branches. Fix these before any punch work starts.

1. **Shared port register.** `wg_config.listen_port` and `wg_config.port` both come
   from `MODBUS_WIREGUARD_PORT`, so the local listen port is forced to the peer
   port. Split them. Peer port defaults to 51820. Local listen port should be
   ephemeral or fixed at a separate register.
2. **Dead PSK.** `preshared_key` is assigned twice and then set to `NULL`. The
   preshared key registers exist and are read, then never used. Either wire the PSK
   into the config or delete the registers; a security feature that silently does
   nothing is worse than none.
3. **Hardcoded mask.** `allowed_ip_mask = "255.255.255.0"`. That is right for the
   `/32` model only if you also set the route correctly. Make the mask a register
   and default it to `255.255.255.255`.
4. **Reconnect rebuilds the interface.** The recovery path is
   `disconnect -> init -> connect`, which tears down the netif and drops every BACnet
   session on the path change. Use `wireguardif_update_endpoint` for a path change,
   and keep the rebuild for a real fault only.

Also add two things that do not exist yet:

- a heap line at boot, `esp_get_free_heap_size()` and
  `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)`, plus the same values after the
  first tunnel handshake. Without these numbers nobody can prove the budget later.
- a tunnel state register: down, handshaking, up on hub, up direct. The installer
  needs to see which path is live.

---

## 8. Tests that decide the result

| Test | Pass condition |
| --- | --- |
| Cone NAT site, cone NAT client | direct path within 10 s |
| Symmetric NAT site | hub path, no session drop |
| Client on mobile 4G | hub path, reconnect under 15 s |
| UDP blocked site | known failure, documented; 443 relay listed as future work |
| BBMD, two subnets | Who-Is returns devices from both subnets as a foreign device |
| FDT expiry | registration refreshed past 600 s, no stall |
| MS/TP device via router | point read and write succeed |
| Token revoke | device drops within 60 s, no further traffic |
| 24 h soak | heap stable within 8 KB, no reconnect storm |
| Path switch | direct to hub and back, BACnet COV subscription survives |

Acceptance numbers:

- direct path adds no more than 20 ms to baseline RTT,
- hub path adds no more than 100 ms,
- handshake succeeds on at least 95 percent of cone NAT attempts,
- no more than 20 KB of internal heap used by the tunnel in total.

---

## 9. Non-goals

- Layer 2 bridging. Not needed once BBMD is on the device.
- Routing site subnets through the shared tunnel.
- Public BACnet. Never.
- Nothing that requires layer 2.
- Pretending one transport covers every site. China and locked IT need 443.
- Porting SoftEther's protocol to the device. See 4.4.
- Making the punch mandatory. The hub path must always work alone.

---

## 10. Questions for Bhavik

1. Is there a production S3 unit free for the pilot, or is the bench unit the only one?
2. Who owns the DigitalOcean account and the domain for the control plane?
3. How many sessions at once must the server carry at launch: 10, 50, 100?
4. Does the Hub with GSM also carry a tunnel, per the GSM guide, or is that a
   separate SKU?
5. At a multi-subnet site, who owns the BDT table: Temco during commissioning, or
   the site's integrator?

---

## 11. Proposed order of work

1. Fix the four defects, add the heap line and the state register. One build.
2. Move the droplet from "WireGuard only" to three units: hub, session API, backups.
3. Hub path end to end, one site, one laptop. This is shippable and does not
   depend on any NAT behaviour.
4. BBMD server mode on the device, multi-subnet site, foreign device client.
5. Punch, with the fallback already in place. Measure the direct-path rate in the
   field before deciding whether it earns its complexity.
6. The TLS 443 path. Required, not optional, if China or locked IT sites are in
   scope. Test from a real mainland connection, not from the office.
