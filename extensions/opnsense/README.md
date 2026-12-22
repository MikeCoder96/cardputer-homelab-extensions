# OPNsense

Read-only status view of an OPNsense firewall: system load, interfaces, gateways and firewall counters.

| Carousel name | Shortcut key | Carousel order | Kind |
|---|---|---|---|
| OPNSENSE | `o` | 20 | Service extension |

## What it shows

- **Overview**: uptime, load (first value of the load average), CPU temperature (`-` if unavailable), memory bar, and tiles for interfaces up (`INTERFACES`), gateways up (`GATEWAYS`) and the sum of all firewall counters (`FW EVENTS`). A status of `online` or `up` counts as up.
- **Interfaces**: list (up to 24) with state dot, description, device and first IPv4 address (prefix removed, `-` if none).
- **Gateways**: list (up to 16) with name, delay, interface, loss and a `DEFAULT` marker for the default gateway.

## Actions

None. The extension only issues GET requests.

## Requirements

An API key and secret, sent as HTTP Basic authentication. HTTPS on the configured port (default 443). All requests are GET:

| Path | Used for |
|---|---|
| `/api/diagnostics/system/system_resources` | Memory used and total |
| `/api/diagnostics/system/system_time` | Uptime and load average |
| `/api/diagnostics/system/system_temperature` | CPU temperature (row with `type` `cpu`); failure is ignored |
| `/api/interfaces/overview/interfaces_info?details=1` | Interfaces |
| `/api/routing/settings/search_gateway` | Gateways |
| `/api/diagnostics/firewall/stats` | Firewall counters (up to 16) |

The source does not name specific privileges. The key's user must be allowed to call these endpoints; a refusal appears as an HTTP error. Only the temperature call may fail without an error.

## Configuration

`secrets.h` macros (defaults from `extension_config.h`):

| Macro | Meaning | Default |
|---|---|---|
| `HOMELAB_OPNSENSE_HOST` | Host or IP | `""` |
| `HOMELAB_OPNSENSE_PORT` | HTTPS port | `443` |
| `HOMELAB_OPNSENSE_TLS_INSECURE` | `1` skips certificate validation | `1` |
| `HOMELAB_OPNSENSE_CA_CERT` | PEM certificate, used when TLS_INSECURE is `0` | `""` |
| `HOMELAB_OPNSENSE_API_KEY` | API key | `""` |
| `HOMELAB_OPNSENSE_API_SECRET` | API secret | `""` |

Settings fields on the device (both read-only; values come from `secrets.h`, nothing is stored in Preferences):

| Category | Field | Notes |
|---|---|---|
| OPNSENSE | Host | Shows `host:port` |
| OPNSENSE | API key | Shows the text `include/secrets.h`, not the key |

## Keys

| View | Key | Effect |
|---|---|---|
| Any | `r` | Refresh |
| Overview | `i` | Open Interfaces |
| Overview | `g` | Open Gateways |
| Interfaces, Gateways | Up / Down | Scroll |
| Interfaces, Gateways | Left | Back to Overview |

Opening the extension refreshes only if the last refresh failed or never ran.

## Troubleshooting

| Message | Cause |
|---|---|
| `WiFi disconnected` | No WiFi connection |
| `OPNsense config missing` | Host, API key or API secret is empty |
| `OPNsense CA missing` | `TLS_INSECURE` is `0` and `CA_CERT` is empty |
| `HTTP init failed` | The HTTP client could not start the request |
| `GET <path> HTTP <code> <detail>` | Non-2xx response; detail is the body cut to 100 characters |
| `Invalid OPNsense JSON` | Response was not valid JSON |
| `OPNsense memory data missing` | `system_resources` had no `memory` object |
| `OPNsense interface data missing` | `interfaces_info` had no `rows` array |
| `OPNsense gateway data missing` | `search_gateway` had no `rows` array |
| `OPNsense firewall data missing` | `firewall/stats` was not a JSON array |

## Source

- `opnsense_extension.h`, `opnsense_extension.cpp`: screens, keys, settings
- `opnsense_client.h`, `opnsense_client.cpp`: HTTPS client and API calls
- `../extension_config.h`: macro defaults
