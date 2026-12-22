# Proxmox

Shows the state of a Proxmox VE node and its VMs and containers, and starts, stops, resets or reboots them from the device.

| Carousel name | Shortcut key | Carousel order | Kind |
|---|---|---|---|
| PROXMOX | `p` | 10 | Service extension |

## What it shows

- **Overview**: node name and status, node uptime, CPU and RAM bars, and tiles for running VMs (`VMS RUNNING`) and running containers (`CONTAINERS UP`). The client picks the first node with status `online`, otherwise the first node returned.
- **Guests**: scrollable list (up to 32) of QEMU VMs and LXC containers with type tag, VMID, name and status.
- **Guest**: name, host node, status, CPU, RAM and disk bars, vCPU count and uptime (if above 0), plus the action buttons.
- **Node**: node status, CPU, RAM, guest count and how many are running, plus the node action buttons.

## Actions

Every action opens a confirmation dialog first. The result (`<Action> requested` or the error) is shown as a banner on the Guest or Node screen.

| Where | Action | Dialog text |
|---|---|---|
| Guest | Start | "Boots the guest." |
| Guest | Shutdown | "Sends a clean shutdown request." |
| Guest | Stop | "Hard stop. Unsaved data may be lost." |
| Guest | Reset | "Hard reset. Unsaved data may be lost." |
| Node | Reboot | "Every guest on this node will stop." |
| Node | Shutdown | "Every guest on this node will stop." |

After a guest action the data is refreshed. After a node action it is not.

## Requirements

An API token (`user@realm!token-name` plus secret), sent as `Authorization: PVEAPIToken=<id>=<secret>`. HTTPS on the configured port (default 8006), base path `/api2/json`.

| Method and path | Used for |
|---|---|
| `GET /nodes` | Node list |
| `GET /nodes/<node>/status` | Node CPU, memory, uptime |
| `GET /cluster/resources?type=vm` | Guest list (only `qemu` and `lxc` entries) |
| `POST /nodes/<node>/<qemu\|lxc>/<vmid>/status/<start\|shutdown\|stop\|reset>` | Guest actions |
| `POST /nodes/<node>/status` with body `command=reboot` or `command=shutdown` | Node actions |

Token privileges: the client does not list privileges. The only one named in the source is in the empty-list message: grant `VM.Audit` on `/vms` to list guests. Power actions need whatever rights Proxmox requires for those calls (not specified in the source); a refused call shows its HTTP error.

## Configuration

`secrets.h` macros (defaults from `extension_config.h`):

| Macro | Meaning | Default |
|---|---|---|
| `HOMELAB_PROXMOX_HOST` | Host or IP | `""` |
| `HOMELAB_PROXMOX_PORT` | API port | `8006` |
| `HOMELAB_PROXMOX_TLS_INSECURE` | `1` skips certificate validation | `1` |
| `HOMELAB_PROXMOX_CA_CERT` | PEM certificate, used when TLS_INSECURE is `0` | `""` |
| `HOMELAB_PROXMOX_TOKEN_ID` | Token ID `user@realm!token-name` | `""` |
| `HOMELAB_PROXMOX_TOKEN_SECRET` | Token secret | `""` |

Settings fields on the device (both read-only; values come from `secrets.h`, nothing is stored in Preferences):

| Category | Field | Notes |
|---|---|---|
| PROXMOX | Host | Shows `host:port` |
| PROXMOX | API token | Shows the text `include/secrets.h`, not the token |

## Keys

| View | Key | Effect |
|---|---|---|
| Overview | `s`, Right, Enter | Open Guests |
| Overview | `n` | Open Node |
| Overview | `r` | Refresh |
| Guests | Up / Down | Select |
| Guests | Right, Enter | Open the selected guest |
| Guests | `n` | Open Node |
| Guests | `r` | Refresh |
| Guests | Left | Back to Overview |
| Guest | `s` / `h` / `x` / `r` | Start / Shutdown / Stop / Reset (with confirmation) |
| Guest | Left | Back to Guests |
| Node | `r` / `s` | Reboot / Shutdown (with confirmation) |
| Node | Left | Back to Overview |

On the error screen the footer offers `R` Retry (handled only on Overview and Guests) and `ESC` Home. Opening the extension refreshes only if the last refresh failed or never ran.

## Troubleshooting

| Message | Cause |
|---|---|
| `WiFi disconnected` | No WiFi connection |
| `Proxmox config missing` | Host, token ID or token secret is empty |
| `Proxmox CA missing` | `TLS_INSECURE` is `0` and `CA_CERT` is empty |
| `HTTP init failed` | The HTTP client could not start the request |
| `<METHOD> <path> HTTP <code> <detail>` | Non-2xx response; detail is the JSON `errors` field or body, cut to 100 characters |
| `Invalid Proxmox JSON` | Response was not valid JSON |
| `No Proxmox nodes` | `/nodes` returned an empty list |
| `Proxmox node name missing` | Selected node has no name |
| `Proxmox resources missing` | `/cluster/resources` returned no `data` array |
| `No guests` (Guests screen) | Empty list; the screen suggests granting `VM.Audit` on `/vms` |

## Source

- `proxmox_extension.h`, `proxmox_extension.cpp`: screens, keys, settings
- `proxmox_client.h`, `proxmox_client.cpp`: HTTPS client and API calls
- `../extension_config.h`: macro defaults
