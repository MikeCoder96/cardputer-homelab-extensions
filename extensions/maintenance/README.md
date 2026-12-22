# Maintenance

Starts, watches and cancels a maintenance shutdown or reboot of the homelab hosts through the maintenance dashboard on the Raspberry Pi.

| | |
|---|---|
| Carousel name | `MAINTENANCE` |
| Shortcut key | `x` |
| Carousel order | 45 |
| Kind | Service extension |

The carousel status is `READY` after the latest dry run passed, `ERROR` after one failed, and not-checked while one is running.

## What it shows

- **Plan view**: one row per target the dashboard lists (at most 4) with a checkbox, label, state word and a short detail (the host, or `this Pi`). A bottom strip holds the `WhatsApp` checkbox (only when the dashboard offers it) and the last result: `Checking hosts...`, `Ready to shut down N host(s)`, a failed step, or a notice. A chip beside the title shows `SHUTDOWN` or `REBOOT` (the mode the plan will use).
- **Run view**: a headline card (`Starts in N s` with a countdown bar, `Checking hosts...`, `Shutting down <host>` / `Rebooting <host>`, `Stopped at <host>`, `Dry run OK`, `All shut down` / `All rebooted`, `Stopped`) and up to 3 step rows with states such as `QUEUED`, `CHECKING`, `SHUTTING DOWN`, `OFF`, `FAILED`, `SKIPPED`, `STOPPED`. Header pills: `COUNTDOWN`, `RUNNING`, `CHECKING`, `FAILED`, `CANCELLED`, `DRY OK`, `DONE`. A run started elsewhere switches the view to Run. While a run is active the screen refreshes every second.
- **Boot check**: after start-up the extension sends a dry run for every target and waits up to 45 s for it to finish, so the carousel shows readiness. Dry runs do not shut anything down.

## Actions

- `T`: dry run of the selected hosts. No confirmation.
- `S`: real run. Asks a confirmation dialog (`SHUTDOWN` or `REBOOT`, the selected host names, button `START`). The note says either `Includes the Pi: it stays off until power-cycled.` (shutdown), `Includes the Pi: it restarts last.` (reboot), or `A countdown starts first. Stop it with Enter.` The firmware itself sends the confirmation word `SHUTDOWN` or `REBOOT` that the dashboard requires.
- Enter in an active Run view: cancel the run.
- Both start actions need the dashboard password and at least one selected host.

## Requirements

The server side is not part of this repository or the firmware repository. It is a NUT dashboard with a root executor (`homelab-maint`) running on the Raspberry Pi, and it must be installed and configured separately. The extension only calls one path, over plain HTTP with a 4 s timeout:

| Request | Must return / accepts |
|---|---|
| `GET /api/maintenance` | 200 with JSON: `enabled` (required; if absent: `This is not the maintenance API. Check host and port.`), `now`, `notify.waha`, `notify.waha_default`, `targets[]` {`id`, `label`, `host`}, `status` {`request_id`, `state`, `message`, `dry_run`, `mode`, `stale`, `countdown_until`, `steps[]` {`id`, `label`, `state`, `detail`}}. Only these fields are read; at most 4 targets and 4 steps are kept. |
| `POST /api/maintenance` `{"action":"start", ...}` | JSON: `targets` (ids), `mode` (`shutdown` or `reboot`), `dry_run`, `waha` (only when offered), `password`, and for real runs `confirm` (`SHUTDOWN` or `REBOOT`). The boot check sends only `targets`, `dry_run`, `password`. |
| `POST /api/maintenance` `{"action":"cancel"}` | Cancels the run. |

Any 2xx on POST is success. Otherwise the dashboard's `{"error": "..."}` text is shown, or `HTTP <code>`. `state` values the code understands: `checking`, `countdown`, `running`, `done`, `failed`, `cancelled`; step states: `ready`, `checking`, `running`, `done`, `failed`, `skipped`, `cancelled`. A target with id `pi` is treated as the Pi itself. Step detail text beginning `API ok, `, `this host`, `token accepted`, `down, waiting`, `rebooted, back`, `rebooting in` is shortened for the screen (`token accepted` is shown as `no Sys.Audit`).

## Configuration

`secrets.h` macros:

| Macro | Meaning | Default |
|---|---|---|
| `HOMELAB_MAINT_HOST` | Dashboard host | `HOMELAB_NUT_HOST` if defined, otherwise empty (`192.168.1.78` in `secrets.example.h`) |
| `HOMELAB_MAINT_PORT` | Dashboard HTTP port | `80` |

There is no macro for the password. Settings on the device (Preferences namespace `maint`):

| Category | Field | Notes |
|---|---|---|
| MAINTENANCE | Dashboard host | Used as `http://<host>:<port>`. |
| MAINTENANCE | Dashboard port | Clamped to 1-65535. |
| MAINTENANCE | Dashboard password | Sent in the `password` field of start requests. Shown in the Settings list as `********` and visible while typing. |

## Keys

Plan view:

| Key | Action |
|---|---|
| Up / Down | Move the cursor (wraps) |
| Enter / Space | Toggle the selected host (or WhatsApp) |
| `W` | Toggle WhatsApp, when offered |
| `M` | Switch between shutdown and reboot |
| `T` | Dry run |
| `S` | Start (with confirmation) |
| `V` | Open the Run view, if a run exists |
| `R` | Reload |

Run view:

| Key | Action |
|---|---|
| Enter | Cancel the run if active, otherwise back to the plan |
| Left | Back to the plan |
| `R` | Reload |

When the dashboard is unreachable only `R` (retry) is handled.

## Troubleshooting

| Shown | Cause |
|---|---|
| `Wi-Fi disconnected` | The Cardputer has no Wi-Fi. |
| `Set the dashboard host in Settings.` | Host is empty. |
| `Invalid host` | The URL could not be built. |
| `HTTP <code>` / HTTP client error | The host answered with another status or could not be reached. |
| `Invalid response from the dashboard` | The reply was not JSON. |
| `This is not the maintenance API. Check host and port.` | The reply has no `enabled` field. |
| `Not set up` / `homelab-maint is not configured on the Pi.` | The API answered `enabled: false`. |
| `Set the dashboard password in Settings.` | `T` or `S` pressed with no password. |
| `Set the password in Settings` (NOT READY) | The boot check had no password. |
| `Select at least one host.` | No target is checked. |
| `The check did not finish in time` | The boot dry run took more than 45 s. |
| `Maintenance service not answering` | The status has `stale: true`: the executor is not updating the run. |
| Dashboard error text (for example a wrong password) | Returned by the dashboard in `error`; the extension does not interpret it. |

## Source

- `maintenance_extension.h`
- `maintenance_extension.cpp`
