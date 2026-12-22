# WireGuard

Keeps a WireGuard VPN tunnel up from the Cardputer to one server, so the homelab services can be reached from outside the local network.

| Carousel name | Shortcut key | Carousel order | Kind |
| --- | --- | --- | --- |
| none (registered as `WIREGUARD`, no carousel entry) | none | none | Background extension |

## What it shows

It has no screens. It contributes:

- Settings fields under the category `WIREGUARD` (see Configuration), including a read-only `Status`.
- A shield badge next to the HOMELAB title, drawn through the `draw_header_badge` hook while the VPN is switched on: green when up, amber while connecting or waiting for Wi-Fi, red for any other state (not configured, error). Nothing is drawn when the VPN is off.
- At boot the shell waits through the `boot_wait` hook and shows `Connecting the VPN...` while the VPN is on, configured, and connecting or waiting for Wi-Fi, so the first service checks go through the tunnel.

States (shown in `Status`):

| State | Status text |
| --- | --- |
| Off | `Off` |
| Not configured | `Local IP not set`, `Endpoint not set`, `Port not set`, `Server key invalid`, `Private key invalid`, `Preshared key invalid` |
| Waiting for Wi-Fi | `Waiting for Wi-Fi` |
| Connecting | `Setting the clock`, `Finding the endpoint`, `Waiting for handshake`, `No handshake yet` (after 5 s) |
| Up | `Connected` |
| Error | `Clock not set`, `Endpoint not found`, `Wi-Fi interface not found`, `Tunnel setup failed` |

## Actions

Setting `VPN` to `On` or `Off` starts or stops the tunnel. There is no confirmation. Any change to a field restarts the tunnel with the new values. The VPN is never switched on by itself: the `secrets.h` profile is only a default for the fields, and `VPN` stays `Off` until set in Settings.

## Requirements

- A WireGuard server with a UDP endpoint reachable from the Cardputer's Wi-Fi network. The endpoint host is resolved by DNS (`WiFi.hostByName`) on every start attempt, so a dynamic-DNS name is fine.
- The clock must be set, because the handshake carries a timestamp. If the clock is not past 2023, it is requested over NTP from `pool.ntp.org`, `time.google.com`, `time.cloudflare.com` (15 s limit).
- Keys are 44-character base64 strings (32 bytes), as printed by `wg genkey` / `wg pubkey` / `wg genpsk`. IPv4 only.

Add the Cardputer as a peer on the server:

1. Generate a key pair for the Cardputer. Its private key goes into the `Private key` field, its public key goes on the server.
2. Pick one unused tunnel address, for example `10.0.0.9`. The Cardputer configures it as a single `/32` address.
3. On the server add a peer with the Cardputer's public key and `AllowedIPs = <that address>/32` (only that address). Optionally add a preshared key and enter it on both sides.
4. On the Cardputer set `Endpoint` and `Port` to the server's, `Server key` to the server's public key, and `Local IP` to the tunnel address.

Example server entry (placeholders):

```
[Peer]
PublicKey = <cardputer-public-key>
AllowedIPs = 10.0.0.9/32
```

Leak behaviour: when the tunnel is built, its interface becomes the default network interface, and the peer sends everything (`0.0.0.0/0`). If the tunnel is down, that traffic is dropped, it does not go out over the local Wi-Fi. When the tunnel is stopped, the previous default interface is restored. Stopping clears the tunnel address first, so clients see it go before the peer does. The server must route or NAT the traffic if services are not on the server itself.

## Configuration

`secrets.h` macros (defaults for the fields; empty values mean unset):

| Macro | Meaning | Default |
| --- | --- | --- |
| `HOMELAB_WG_LOCAL_IP` | This device's tunnel address, without `/32` | empty |
| `HOMELAB_WG_ENDPOINT` | Server host | empty |
| `HOMELAB_WG_PORT` | Server UDP port | `51820` |
| `HOMELAB_WG_SERVER_PUBLIC_KEY` | Server public key | empty |
| `HOMELAB_WG_PRIVATE_KEY` | This device's private key | empty |
| `HOMELAB_WG_PRESHARED_KEY` | Optional preshared key | empty |
| `HOMELAB_WG_KEEPALIVE` | Persistent keepalive in seconds, 0 = off | `25` |

Settings on the device (category `WIREGUARD`, saved in Preferences namespace `wireguard`, they override the macros):

| Field | Notes |
| --- | --- |
| VPN | Choice `Off` / `On`, changed with Left/Right and Enter |
| Status | Read-only, see states above |
| Local IP | Must be a valid IPv4 address, not `0.0.0.0` |
| Endpoint | Server host or name |
| Port | Clamped to 1-65535 |
| Server key | Server public key |
| Private key | Masked in the list, shown while editing |
| Preshared key | Optional, masked in the list, shown while editing |
| Keepalive | Slider 0-120 s in steps of 5 |

Security: keys set in `secrets.h` are compiled into the firmware image and are stored there unencrypted. Anyone with the image or flash dump can read them. Use a key pair dedicated to the Cardputer, and prefer entering keys in Settings if that is not acceptable. Keys saved in Settings are stored in Preferences (NVS) as plain text as well: the firmware enables neither NVS nor flash encryption.

## Keys

None. The extension has no screen and no `handle_key`.

## Troubleshooting

| Status | Cause |
| --- | --- |
| `Local IP not set`, `Endpoint not set`, `Port not set` | The field is empty or invalid. |
| `Server key invalid`, `Private key invalid`, `Preshared key invalid` | Not a 44-character base64 string decoding to 32 bytes. |
| `Waiting for Wi-Fi` | Wi-Fi is not connected; the tunnel stops and restarts when it returns. |
| `Clock not set` | NTP did not answer within 15 s. Retried after 10 s. |
| `Endpoint not found` | DNS lookup of the endpoint failed. Retried after 10 s. |
| `Wi-Fi interface not found` | The Wi-Fi station interface could not be looked up. |
| `Tunnel setup failed` | lwIP setup or peer add/connect failed. If the interface could not be created, it is not retried until a setting changes. |
| `No handshake yet` | No handshake 5 s after start. The tunnel is rebuilt (and the endpoint resolved again) if it stays down for 30 s; retry delay 10 s. Check endpoint, port, keys and that the server has this device's public key and allowed IP. |

## Source

- `wireguard_extension.h`
- `wireguard_extension.cpp`
- `esp_wireguard/`: vendored WireGuard library for lwIP (see its own README)
