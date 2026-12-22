# Jellyfin

File app that shows Jellyfin server info, library counts and active sessions.

| Carousel name | Shortcut | Order | Kind |
| --- | --- | --- | --- |
| JELLYFIN | `j` | 60 | file app |

## What it shows

- `SERVER` (`ServerName`) and `VERSION` (`Version`).
- Three tiles: `MOVIES` (`MovieCount`), `SERIES` (`SeriesCount`), `ACTIVE` (number of sessions).
- Status is ONLINE when `StartupWizardCompleted` is `true`.
- A `SESSIONS` list, opened with Enter: user name (`UserName`) and client (`Client`) per session.

The app is read-only.

## Requirements

HTTP GET requests to `base_url` (default `http://192.168.1.40:8096`, edit it in the JSON):

- `/System/Info/Public`
- `/Items/Counts`
- `/Sessions?activeWithinSeconds=600`

Header: `X-Emby-Token: {api_key}`, where `{api_key}` is an API key created in the Jellyfin dashboard.

## Settings

| Key | Label | Secret |
| --- | --- | --- |
| `api_key` | API key | yes |

## Install

- SD card: copy `apps/jellyfin/jellyfin.json` to `/apps/` on the card (FAT32). An SD file replaces an internal app with the same file name.
- Internal flash: copy it to `data/apps/` in the firmware repository (`MikeCoder96/cardputer-homelab`), then run `pio run -t uploadfs`.

Edit `base_url` first, restart the Cardputer, then enter the settings listed above in **Settings**.

## Validate and preview

From the root of the extensions repository:

```sh
python3 tools/validate_app.py apps/jellyfin/jellyfin.json
python3 tools/validate_app.py apps/jellyfin/jellyfin.json --sample REQUEST=response.json
python3 tools/validate_app.py apps/jellyfin/jellyfin.json --fetch --set api_key=YOUR_VALUE
```

`--sample REQUEST=FILE` uses a saved response for a request name; `--fetch` sends the requests from your computer; `--set KEY=VALUE` fills `{KEY}` placeholders when fetching. Exit status is 0 when the file is valid.

## Troubleshooting

- INVALID status in the carousel: the file failed parsing; the parse error is shown on the device.
- Requests time out after 6 seconds; errors are shown in the app with `R` to retry.
- HTTPS certificates are not verified.

## Source

- `apps/jellyfin/jellyfin.json`
- Format: [`../README.md`](../README.md), [`../app.schema.json`](../app.schema.json)
