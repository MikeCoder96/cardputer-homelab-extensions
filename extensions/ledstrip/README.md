# LED Strip

Controls a Bluetooth LE LED strip (HappyLighting/QHM type) through an HTTP bridge: power, colour, brightness and built-in effects.

| Carousel name | Shortcut key | Carousel order | Kind |
| --- | --- | --- | --- |
| LED STRIP | `l` | 50 | Service extension |

## What it shows

One screen. The header pill shows `NOT CHECKED` (no request made yet), `SENDING` (request in progress), `ERROR`, or `ON` / `OFF`.

- A swatch with the current colour (`OFF` when the strip is off, a rainbow ring with `FX` while an effect runs).
- The mode label: `Color`, `White` (static mode with white selected), the effect name reported by the bridge, or `Mode <n>`.
- `BRIGHT` bar and percentage (shown as `-` while an effect runs), `SPEED` bar and value.
- The eight colour presets, numbered 1-8: red, orange, yellow, green, cyan, blue, purple, white.
- A red banner with the last error when a request failed but an earlier state is known. If no state was ever received, a `Strip unavailable` message with the error is shown, with `R` to retry and `ESC` for home.

## Actions

Every key press that changes the strip sends a request immediately; there are no confirmation prompts.

- Power on/off toggle.
- Colour preset (sets brightness to the current level).
- Brightness in steps of 10, minimum 10, maximum 100.
- Next/previous built-in effect (22 modes: 37 to 56, 97 and 98). Stepping with no effect running starts at the first (next) or last (previous).
- Effect speed 1-31 (lower value is faster). It is sent only if an effect is running.

## Requirements

An HTTP bridge reachable from the Cardputer that talks to the strip over BLE. It is not part of this repository; the extension only expects these endpoints, no authentication, plain `http://host:port`:

| Method and path | Body | Used for |
| --- | --- | --- |
| `GET /api/state` | none | Initial and refresh read |
| `POST /api/power` | `{"on":true}` or `{"on":false}` | Power |
| `POST /api/color` | `{"r":..,"g":..,"b":..,"brightness":..}` | Colour and brightness |
| `POST /api/mode` | `{"mode":<n>,"speed":<n>}` | Effects and speed |

Every endpoint must answer HTTP 200 with the new state as JSON: `connected`, `name`, `on`, `mode`, `mode_name`, `speed`, `r`, `g`, `b`, `w`. The strip's static mode is `0x41` (65). The bridge reports RGB already scaled by brightness. Request timeout is 12 s (the bridge may need to scan over Bluetooth), connect timeout 5 s. Wi-Fi must be connected.

## Configuration

`secrets.h` macros (both optional):

| Macro | Meaning | Default |
| --- | --- | --- |
| `HOMELAB_LEDSTRIP_HOST` | Bridge host or IP | empty (example file: `192.168.1.58`) |
| `HOMELAB_LEDSTRIP_PORT` | Bridge port | `8780` |

Settings on the device (stored in Preferences namespace `ledstrip`, they override the macros):

| Category | Field | Notes |
| --- | --- | --- |
| LED STRIP | Host | Bridge host or IP |
| LED STRIP | Port | Clamped to 1-65535 |

## Keys

| Key | Action |
| --- | --- |
| `1`-`8` | Apply colour preset |
| Enter, Space | Toggle power |
| Up / Down | Brightness +10 / -10 |
| Right, `]` | Next effect |
| `[` | Previous effect |
| `=` | Speed value -1 (faster) |
| `-` | Speed value +1 (slower) |
| `r` | Reload state from the bridge |

Esc returns to the home carousel (shell behaviour).

## Troubleshooting

| Text | Cause |
| --- | --- |
| `Wi-Fi disconnected` | The Cardputer is not on Wi-Fi. |
| `Set the LED STRIP host in Settings.` | No host in `secrets.h` or Settings. |
| `Invalid host` | The URL could not be built from host and port. |
| `HTTP <code>: <text>` | The bridge answered with a non-200 status. The comment in the code says 503 carries the Bluetooth error, for example `strip not found`. |
| Connection or timeout error text (from `HTTPClient`) | Bridge unreachable or no answer within the timeout. |
| `Invalid response from bridge` | The 200 response was not valid JSON. |

The carousel status follows whether the last request succeeded.

## Source

- `ledstrip_extension.h`
- `ledstrip_extension.cpp`
