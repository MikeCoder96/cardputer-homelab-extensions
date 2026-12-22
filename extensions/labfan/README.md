# Lab Fan

Shows and controls the LabFanControl ESP32 fan controller over HTTP: fan duty, RPM, UPS power, auto/manual mode, and the power-to-speed curve.

| | |
|---|---|
| Carousel name | `LAB FAN` |
| Shortcut key | `f` |
| Carousel order | 55 |
| Kind | Service extension |

## What it shows

- **Live view** (default): a duty gauge in percent with the RPM below it (`no tach` when RPM is 0 while duty is above 0), the UPS power in watts with the UPS name and the age of the reading (or the controller's NUT error), and a chart of the auto curve. The chart marks the current UPS power and the resulting fan speed; in manual mode it also draws the manual percent as a dashed line. The header pill shows `AUTO`, `MANUAL` or `FAILSAFE` (auto mode while the controller reports failsafe).
- **Curve editor** (`C`): the curve as a chart with the selected point highlighted, its watts and percent, and the point number. The header pill shows `CURVE`, or `UNSAVED` after a change.

## Actions

- Switch auto/manual, set a manual speed (`0`-`9`, Up/Down, `M`). No confirmation is asked; the change is sent at once and the state is read back.
- Save a curve (Enter in the editor). No confirmation; the controller may refuse it and its message is shown.

## Requirements

A LabFanControl controller reachable by IP address. The extension does not resolve mDNS names such as `lanfan.local`. It calls, over plain HTTP with a 4 s timeout:

| Request | Use |
|---|---|
| `GET /api/status` | Must return 200 with JSON: `mode` (`"manual"` or otherwise auto), `percent`, `rpm`, `failsafe`, `nut` {`ok`, `has_value`, `watts`, `age_s`, `ups`, `error`}, `settings` {`manual_percent`, `failsafe_percent`, `curve`}. |
| `POST /api/mode` | Form body `mode=manual&percent=<0-100>` or `mode=auto`. Any 2xx is success (the code expects 204 without a body); status is re-read afterwards. |
| `POST /api/settings` | Form body `curve=<watts>:<percent>,<watts>:<percent>,...`. Any 2xx is success; on other codes the response body is shown as the error. |

`settings.curve` is an array of `{"w": watts, "p": percent}`. Limits stated in the code as the controller's (its `curve.h`): 2 to 8 points, watts increasing, up to 5000 W.

Older controller firmware: if `settings.curve` is missing, the extension reads `settings.watts_low`, `percent_low`, `watts_high`, `percent_high` (defaults 50 W/20 % and 300 W/100 %) and shows them as a two-point line. Live view, auto/manual and speed control still work, but pressing `C` shows `Update the controller firmware to edit the curve` and the editor does not open.

## Configuration

`secrets.h` macros (defaults used until something is saved in Settings):

| Macro | Meaning | Default |
|---|---|---|
| `HOMELAB_FAN_HOST` | Controller IP address | empty (`192.168.1.104` in `secrets.example.h`) |
| `HOMELAB_FAN_PORT` | Controller HTTP port | `80` |

Settings on the device (stored in Preferences namespace `labfan`):

| Category | Field | Notes |
|---|---|---|
| LAB FAN | Host | IP address or host name used in `http://<host>:<port>`. |
| LAB FAN | Port | Clamped to 1-65535. |

## Keys

Live view:

| Key | Action |
|---|---|
| Enter / Space | Toggle auto and manual (manual uses the controller's `manual_percent`) |
| `0`-`9` | Manual speed: `1`-`9` = 10-90 %, `0` = 100 % |
| Up / Down | Manual speed +5 / -5 % from the current manual percent (or current duty in auto) |
| `A` | Auto mode |
| `M` | Manual mode at the controller's manual percent |
| `C` | Open the curve editor |
| `R` | Reload |

Curve editor:

| Key | Action |
|---|---|
| Left / Right | Select point |
| Up / Down | Selected point's fan percent +5 / -5 (0-100) |
| `0`-`9` | Set the point's percent (`1`-`9` = 10-90 %, `0` = 100 %) |
| `=` / `-` | Point watts +5 / -5 |
| `]` / `[` | Point watts +25 / -25 |
| `A` | Add a point after the selected one |
| `D` | Delete the selected point |
| Enter | Save to the controller (closes the editor without sending when nothing changed) |
| Esc | Leave the editor without saving |

Editor limits enforced on the device: a point cannot move past its neighbours (at least 1 W apart) or beyond 0-5000 W; percent is 0-100; at most 8 points (`At most 8 points`); at least 2 (`A curve needs at least 2 points`). A new point goes halfway between the selected point and the next (watts rounded, percent averaged), or 50 W after the last point with the same percent. If there is less than 2 W between the points: `No room here: move a neighbour first`; if the last point plus 50 W exceeds 5000 W: `No room after the last point`. The edited curve is sent only on save.

## Troubleshooting

| Shown | Cause |
|---|---|
| `Wi-Fi disconnected` | The Cardputer has no Wi-Fi. |
| `Set the LAB FAN host in Settings.` | Host is empty. |
| `Invalid host` | The URL could not be built from host and port. |
| `HTTP <code>` or an HTTP client error text | The controller answered with another status or could not be reached (timeout 4 s). |
| `Invalid response from controller` | `/api/status` did not return valid JSON; check host and port. |
| `Controller unavailable` screen | Any of the above on the last refresh. `R` retries. |
| `SENDING` pill | A mode or curve request is in flight. |
| Red text under `UPS` | The controller's `nut.error`: it cannot read power from NUT. |
| Curve save error text | The controller's own refusal message, for example `curve: watts must be higher than the point before`. |

## Source

- `labfan_extension.h`
- `labfan_extension.cpp`
