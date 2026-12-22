# Home Assistant

File app that shows the API status and three sensor states from Home Assistant.

| Carousel name | Shortcut | Order | Kind |
| --- | --- | --- | --- |
| HOME ASSISTANT | `h` | 70 | file app |

## What it shows

- `LIVING ROOM`: `state` of `sensor.living_room_temperature`, as temperature.
- `HUMIDITY`: `state` of `sensor.living_room_humidity`, as a number with ` %`.
- `POWER`: a bar for `state` of `sensor.house_power`, scale 0-5000, unit ` W`.
- Status is ONLINE when `message` in `/api/` equals `API running.`.

The app is read-only; it cannot call services or toggle entities.

## Requirements

HTTP GET requests to `base_url` (default `http://192.168.1.30:8123`, edit it in the JSON):

- `/api/`
- `/api/states/sensor.living_room_temperature`
- `/api/states/sensor.living_room_humidity`
- `/api/states/sensor.house_power`

Header: `Authorization: Bearer {token}`, where `{token}` is a long-lived access token from the Home Assistant profile page. Edit the three entity ids in the JSON to match your installation.

## Settings

| Key | Label | Secret |
| --- | --- | --- |
| `token` | Access token | yes |

## Install

- SD card: copy `apps/home-assistant/home-assistant.json` to `/apps/` on the card (FAT32). An SD file replaces an internal app with the same file name.
- Internal flash: copy it to `data/apps/` in the firmware repository (`MikeCoder96/cardputer-homelab`), then run `pio run -t uploadfs`.

Edit `base_url` first, restart the Cardputer, then enter the settings listed above in **Settings**.

## Validate and preview

From the root of the extensions repository:

```sh
python3 tools/validate_app.py apps/home-assistant/home-assistant.json
python3 tools/validate_app.py apps/home-assistant/home-assistant.json --sample REQUEST=response.json
python3 tools/validate_app.py apps/home-assistant/home-assistant.json --fetch --set token=YOUR_VALUE
```

`--sample REQUEST=FILE` uses a saved response for a request name; `--fetch` sends the requests from your computer; `--set KEY=VALUE` fills `{KEY}` placeholders when fetching. Exit status is 0 when the file is valid.

## Troubleshooting

- INVALID status in the carousel: the file failed parsing; the parse error is shown on the device.
- Requests time out after 6 seconds; errors are shown in the app with `R` to retry.
- HTTPS certificates are not verified.

## Source

- `apps/home-assistant/home-assistant.json`
- Format: [`../README.md`](../README.md), [`../app.schema.json`](../app.schema.json)
