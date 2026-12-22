# AdGuard Home

File app that shows AdGuard Home DNS query and blocking statistics.

| Carousel name | Shortcut | Order | Kind |
| --- | --- | --- | --- |
| ADGUARD | `a` | 50 | file app |

## What it shows

- A ring gauge `BLOCKED`: `num_blocked_filtering` out of `num_dns_queries`.
- Rows: `QUERIES` (`num_dns_queries`), `BLOCKED` (`num_blocked_filtering`), `VERSION` (`version`), `FILTERING` (`protection_enabled`).
- Status is ONLINE when `running` in `/control/status` is `true`.

The app is read-only; it cannot enable or disable protection.

## Requirements

HTTP GET requests to `base_url` (default `http://192.168.1.2`, edit it in the JSON):

- `/control/status`
- `/control/stats`

Auth: HTTP Basic with `{user}` and `{password}`, taken from the settings.

## Settings

| Key | Label | Secret |
| --- | --- | --- |
| `user` | Username | no |
| `password` | Password | yes |

## Install

- SD card: copy `apps/adguard-home/adguard-home.json` to `/apps/` on the card (FAT32). An SD file replaces an internal app with the same file name.
- Internal flash: copy it to `data/apps/` in the firmware repository (`MikeCoder96/cardputer-homelab`), then run `pio run -t uploadfs`.

Edit `base_url` first, restart the Cardputer, then enter the settings listed above in **Settings**.

## Validate and preview

From the root of the extensions repository:

```sh
python3 tools/validate_app.py apps/adguard-home/adguard-home.json
python3 tools/validate_app.py apps/adguard-home/adguard-home.json --sample REQUEST=response.json
python3 tools/validate_app.py apps/adguard-home/adguard-home.json --fetch --set user=YOUR_VALUE
```

`--sample REQUEST=FILE` uses a saved response for a request name; `--fetch` sends the requests from your computer; `--set KEY=VALUE` fills `{KEY}` placeholders when fetching. Exit status is 0 when the file is valid.

## Troubleshooting

- INVALID status in the carousel: the file failed parsing; the parse error is shown on the device.
- Requests time out after 6 seconds; errors are shown in the app with `R` to retry.
- HTTPS certificates are not verified.

## Source

- `apps/adguard-home/adguard-home.json`
- Format: [`../README.md`](../README.md), [`../app.schema.json`](../app.schema.json)
