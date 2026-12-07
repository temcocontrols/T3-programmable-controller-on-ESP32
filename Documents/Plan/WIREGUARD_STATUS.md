# WireGuard status on Modbus - one answer for every surface

Revision: 1. Date: 2026-12-07. Branch: `plc/wireguard-status`, cut from `maurice`.

## The gap

A customer who buys the tunnel currently cannot see it. The WireGuard block at
2100-2208 carries the keys, the addresses and the port, and nothing carries the
state. T3000 can write a tunnel and cannot tell whether it came up. The CM5 side
ran `wg show` and a human read the output.

Two facts made this cheap to fix:

1. `wireguard_gateway_task` already knows the answer. It knows whether the config
   is complete, whether an underlay is up, and whether the peer handshake
   finished. It just never said so on a register.
2. The block read path in `modbus.c` already routes 2100-2250 to
   `wireguard_read_by_block()`. A new address inside that range needs no new
   route, no new BACnet object and no new API endpoint.

## What this branch adds

- register 2210 `MODBUS_WIREGUARD_STATE`, read-only
- register 2211 `MODBUS_WIREGUARD_UNDERLAY_ACTIVE`, read-only
- `wireguard_app_state()` and `wireguard_app_underlay()` in `WireGuard_App.c`
- `wireguard_state_t` and `wireguard_underlay_t` in `WireGuard_App.h`
- this page

Register 2209 stays free. It was reserved for an underlay selector, and a selector
would be a second settings set beside the network policy that
`hub_network_manager` already owns. The tunnel follows that policy today. If a site
ever needs to pin the tunnel to Ethernet, the pin belongs in the network manager,
not in the WireGuard block.

## Value maps

State, register 2210:

| value | meaning | cause |
|---|---|---|
| 0 | disabled | `wireguard_enable` is 0 |
| 1 | incomplete | enabled, but a key or an address is empty |
| 2 | no underlay | enabled, but neither Wi-Fi nor LTE has an address |
| 3 | connecting | tunnel started, handshake not complete |
| 4 | up | handshake done, tunnel is the default route |

Underlay, register 2211: 0 none, 1 Wi-Fi, 2 LTE.

## What it deliberately does not do

- It stores nothing and saves nothing. Both values are computed on every read from
  flags the gateway task already keeps, so a stale register cannot disagree with
  the tunnel.
- It does not add a register write path. A write to 2210 or 2211 is ignored, and
  no flash write follows.
- It does not report bytes, handshake age or peer endpoint. Those need counters
  inside `esp_wireguard` that the component does not expose today. They are worth
  adding when the site asks for a traffic graph, not before.

## Bench check

1. With `wireguard_enable` = 0, read 2210. It must be 0.
2. Write a private key and a peer public key but leave the local IP empty. Read
   2210. It must be 1.
3. Fill the addresses with the board on Wi-Fi and no peer listening. Read 2210. It
   must be 3, and 2211 must be 1.
4. Start a real peer. Read 2210 until it shows 4. Pull the Wi-Fi AP and watch 2210
   fall back to 2 and 2211 to 0.

Reading four registers with `modbus` FC3 on unit 1 is enough; no screen is needed.
