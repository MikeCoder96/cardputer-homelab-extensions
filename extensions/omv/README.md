# OpenMediaVault

Shows filesystem usage, shares and disk temperatures from an OpenMediaVault server.

| Carousel name | Shortcut key | Carousel order | Kind |
|---|---|---|---|
| OPENMEDIAVAULT | `m` | 30 | service extension |

## What it shows

- **Overview (STORAGE):** total used and free space summed over all mounted filesystems, a usage ring, and the number of volumes and disks. Pill: `ONLINE`.
- **Volume (`F`):** one filesystem at a time: label (or device name), type, mount point, used / free / total, and the names of the shared folders on it. Shows a counter and a usage ring.
- **Disk (`D`):** one physical disk at a time: model, device, size, and temperature with a ring. Thermal state: `Normal`, `Warm` (45 C or more), `Hot` (55 C or more), `Unknown` when no temperature is reported (`N/A` on the ring).

Lists hold up to 24 filesystems, 48 shares and 24 disks. Data is loaded at start-up, and again when the screen is opened while the last request failed, or on `R`.

## Actions

None. The extension only reads.

## Requirements

- OpenMediaVault reachable over HTTP or HTTPS with its JSON-RPC endpoint `POST /rpc.php`.
- An OMV account that can log in through the web interface and call these RPCs:
  - `session.login` (username, password; the `sessionid` in the reply is sent back as the `OPENMEDIAVAULT-SESSIONID` cookie)
  - `FileSystemMgmt.enumerateMountedFilesystems` with `{"includeroot":true}`
  - `ShareMgmt.enumerateSharedFolders` with `{"start":0,"limit":100}`
  - `DiskMgmt.enumerateDevices`
- A new login is made on every refresh.

## Configuration

`secrets.h` macros:

| Macro | Meaning | Default |
|---|---|---|
| `HOMELAB_OMV_HOST` | OMV host or IP | `""` (extension reports "OMV host missing") |
| `HOMELAB_OMV_PORT` | HTTP(S) port | `80` |
| `HOMELAB_OMV_TLS` | `1` to use HTTPS | `0` |
| `HOMELAB_OMV_TLS_INSECURE` | `1` skips certificate verification | `1` |
| `HOMELAB_OMV_CA_CERT` | PEM CA certificate, used when TLS is on and insecure is `0` | `""` |

Settings fields on the device:

| Category | Field | Notes |
|---|---|---|
| OPENMEDIAVAULT | Host | Read-only; shows `host:port` from `secrets.h`. |
| OPENMEDIAVAULT | Username | Editable. |
| OPENMEDIAVAULT | Password | Editable, masked. |

Username and password are stored in the extension's own `omv` Preferences namespace (keys `user`, `pass`); if that namespace has no `user` key, they are migrated once from the old shell `homelab` namespace (`omv_user`, `omv_pass`) on first read, and the old keys are removed.

## Keys

| Key | Action |
|---|---|
| `R` | Reload (any screen) |
| `F` | Overview: open volumes |
| `D` | Overview: open disks |
| Up / Down | Volumes and disks: previous / next item (wraps) |
| Left | Volumes and disks: back to overview |

`Esc` returns to the home carousel.

## Troubleshooting

| Text | Cause |
|---|---|
| `WiFi disconnected` | The device is not connected to WiFi. |
| `OMV host missing` | `HOMELAB_OMV_HOST` is empty. |
| `OMV CA missing` | TLS on, insecure off, and `HOMELAB_OMV_CA_CERT` is empty. |
| `OMV credentials missing` | Username or password not set in Settings. |
| `OMV HTTP init failed` | The HTTP client could not start for the URL. |
| `OMV HTTP <code>` | `/rpc.php` answered with a non-2xx status. |
| `Invalid OMV JSON` | The reply body was not valid JSON. |
| `OMV session ID missing` | Login reply had no session id. |
| `OMV login failed` or the OMV error message | Login or an RPC returned an error. |
| `OMV RPC failed` | An RPC returned an error without a message. |
| `OMV filesystem data missing`, `OMV share data missing`, `OMV disk data missing` | The reply had no list in `response` or `response.data`. |
| `No volumes` / `No disks` | OMV returned an empty list. |

Errors are shown on a `Request failed` screen with `R` to retry.

## Source

- `omv_extension.h`, `omv_extension.cpp`: UI, settings, login storage.
- `omv_client.h`, `omv_client.cpp`: JSON-RPC client.
