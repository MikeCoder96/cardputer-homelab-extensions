# NUT UPS

Shows the state of a UPS by querying a NUT server (`upsd`).

| Carousel name | Shortcut key | Carousel order | Kind |
|---|---|---|---|
| NUT UPS | `n` | 40 | service extension |

## What it shows

One screen. The header pill shows the power state from `ups.status`: `LOW BATTERY` (flag `LB`), `ON BATTERY` (`OB`), `ON LINE` (`OL`), otherwise the raw status text or `UNKNOWN`.

- Battery ring with `battery.charge` (red at 20% or less, yellow at 50% or less, otherwise green).
- UPS model text from `LIST UPS` (or the UPS name) and `name@host`.
- Load bar from `ups.load`.
- Power: `ups.realpower` in W; if missing, `ups.load` x `ups.realpower.nominal`; otherwise `-`.
- Input voltage from `input.voltage`.
- Runtime from `battery.runtime` when it is above 0, otherwise temperature from `ups.temperature` (`-` when absent).

The extension refreshes at start-up, on every Home-refresh tick, on `R`, and when opened while offline.

## Actions

None. The extension only reads.

## Requirements

- A reachable NUT server speaking the plain-text protocol over TCP (no authentication or TLS is used).
- Commands sent: `LIST UPS` (only when the UPS name or model text is unknown), `LIST VAR <ups>`, `LOGOUT`.

## Configuration

`secrets.h` macros (defaults only; values saved in Settings take precedence):

| Macro | Meaning | Default |
|---|---|---|
| `HOMELAB_NUT_HOST` | NUT server host or IP | `""` |
| `HOMELAB_NUT_PORT` | NUT server port | `3493` |
| `HOMELAB_NUT_UPS` | UPS name; when empty, the first UPS from `LIST UPS` is used | `""` |

Settings fields on the device (stored in the `nut` Preferences namespace):

| Category | Field | Notes |
|---|---|---|
| NUT UPS | Host | Overrides `HOMELAB_NUT_HOST`. |
| NUT UPS | Port | Clamped to 1-65535. |
| NUT UPS | UPS name | Empty means auto-discover with `LIST UPS`. |

## Keys

| Key | Action |
|---|---|
| `R` | Reload |

`Esc` returns to the home carousel.

## Troubleshooting

| Text | Cause |
|---|---|
| `WiFi disconnected` | The device is not connected to WiFi. |
| `Set the NUT host in Settings.` | No host from Settings or `HOMELAB_NUT_HOST`. |
| `Cannot reach <host>:<port>` | TCP connection failed (3 s timeout). |
| `No UPS found` | `LIST UPS` returned no UPS. |
| `NUT ERR <code>` | The server answered a command with an `ERR` line (for example an unknown UPS name). |
| `NUT response timeout` | No reply line within 3 s. |

Errors are shown as `UPS unavailable` with `R` to retry.

## Source

- `nut_extension.h`, `nut_extension.cpp`: protocol client, settings, UI.
