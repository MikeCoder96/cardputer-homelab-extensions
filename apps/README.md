# File apps

A file app is a JSON file that adds a read-only dashboard to the home carousel without rebuilding the firmware. At boot the firmware (repository `MikeCoder96/cardputer-homelab`) loads every `/apps/*.json` file from:

1. the microSD card (`/apps/` on the card), then
2. the internal flash filesystem (`data/apps/` in the firmware repository, uploaded with `pio run -t uploadfs`).

An app on the SD card replaces an internal app with the same file name. Up to 8 file apps are loaded. Restart the Cardputer after adding or changing files.

File apps read HTTP/HTTPS JSON APIs and display values. They cannot run actions (restart, stop, toggle); write a compiled extension for that (see [Create an extension](../README.md#create-an-extension)).

## Creating apps with AI

- **Chat assistants** (ChatGPT, Claude, Gemini): paste [`AI_PROMPT.md`](AI_PROMPT.md) into the chat, then describe the service. The prompt contains the full format, limits, and a checklist, and asks you for real API responses.
- **Coding agents** working in this repository read [`../AGENTS.md`](../AGENTS.md).
- **Editors**: add `"$schema": "../app.schema.json"` (or the path to [`app.schema.json`](app.schema.json)) for autocompletion and inline errors. The firmware ignores the key.
- **Validate and preview** any app (run from the root of this extensions repository) before installing it. The validator checks the firmware's rules and limits. With `--sample` or `--fetch` it also prints the values the device would show:

  ```sh
  python3 tools/validate_app.py apps/myapp/myapp.json
  python3 tools/validate_app.py apps/myapp/myapp.json --sample stats=stats.json
  python3 tools/validate_app.py apps/myapp/myapp.json --fetch --set api_key=...
  ```

## Install an app

Internal flash (from the firmware repository, with this repository checked out beside it):

```sh
cp ../cardputer-homelab-extensions/apps/jellyfin/jellyfin.json data/apps/
# edit base_url in data/apps/jellyfin.json
pio run -t uploadfs
```

SD card: copy the `.json` file (and optional logo) into an `apps` folder at the root of a FAT32 card.

Then open **Settings** on the Cardputer to enter the app's API key or password, leave Settings, and the app refreshes.

`data/apps/*` in the firmware repository is git-ignored because installed apps contain local addresses. Keep reusable, address-free versions in `apps/<id>/<id>.json` in this repository.

## Example

```json
{
  "name": "JELLYFIN",
  "shortcut": "j",
  "order": 60,
  "color": "#AA5CC3",
  "icon": "media",
  "base_url": "http://192.168.1.40:8096",
  "headers": { "X-Emby-Token": "{api_key}" },
  "settings": [{ "key": "api_key", "label": "API key", "secret": true }],
  "requests": {
    "info": "/System/Info/Public",
    "counts": "/Items/Counts"
  },
  "status": { "request": "info", "value": "StartupWizardCompleted", "online": [true] },
  "widgets": [
    { "type": "pair", "label": "VERSION", "request": "info", "value": "Version" },
    { "type": "tiles", "items": [
      { "label": "MOVIES", "request": "counts", "value": "MovieCount", "format": "count" },
      { "label": "SERIES", "request": "counts", "value": "SeriesCount", "format": "count" }
    ]}
  ]
}
```

More complete examples are in this folder: [`jellyfin/`](jellyfin/), [`adguard-home/`](adguard-home/), [`home-assistant/`](home-assistant/). Adjust addresses, entity names, and fields to your installation.

## Reference

### App

| Key | Required | Description |
| --- | --- | --- |
| `name` | yes | Carousel and header title. Keep it short (about 14 characters). |
| `base_url` | yes | `http://host:port` or `https://host:port`. HTTPS certificates are not verified, which suits self-signed local services. |
| `requests` | yes | Object of up to 4 named GET paths appended to `base_url`, for example `{ "stats": "/api/stats" }`. |
| `shortcut` | no | One lowercase letter that opens the app from the home screen. Must not clash with `p o m n l f s` or `b r`. |
| `order` | no | Carousel position; built-ins use 10-55, Settings 1000. Default 100. |
| `color` | no | Accent color `#RRGGBB`. |
| `icon` | no | Built-in icon: `server`, `shield`, `media`, `home`, `database`, `chart`, `globe`. Default: first letter of the name. |
| `logo` | no | PNG file name in the same `apps` folder, 64x64, at most 12 KB. Overrides `icon`. |
| `headers` | no | Up to 4 request headers. |
| `basic_auth` | no | `{ "username": "...", "password": "..." }` for HTTP Basic authentication. |
| `settings` | no | Up to 4 fields shown in the Settings screen and stored on the device. |
| `status` | no | Rule that decides the ONLINE/ERROR status. Without it the app is ONLINE when every request succeeds. |
| `gauge` | no | One ring gauge on the left; widgets then use the right column. |
| `widgets` | no | Up to 8 rows drawn top to bottom. Rows that do not fit are skipped. |
| `list` | no | A scrollable list opened with Enter. |

### Settings and placeholders

```json
"settings": [{ "key": "token", "label": "Access token", "secret": true, "default": "" }]
```

`key` is 1-15 characters. Values are entered in the Cardputer Settings screen and stored in NVS, not in the JSON file. Use `{key}` anywhere in request paths, header values, or `basic_auth` to insert the value, for example `"Authorization": "Bearer {token}"`.

### Values

Every widget value has the same keys:

| Key | Description |
| --- | --- |
| `label` | Short caption. |
| `request` | Request name. Optional when the app has a single request. |
| `value` | Path into the JSON response: dot-separated keys and array indices, for example `data.0.status`. `""` is the whole response. A path that points to an array or object yields its element count. |
| `format` | `text` (default), `number`, `count` (1.2K, 3.4M), `bytes`, `percent` (0-100), `duration` (seconds), `temperature` (°C). |
| `unit` | Suffix for `text` and `number`, for example `" W"`. |

### Widgets

| `type` | Height | Description |
| --- | --- | --- |
| `pair` | 17 px | Label on the left, value on the right. |
| `metric` | 14 px | Label, bar, and value. `max` is a number (default 100) or a path in the same request. |
| `tiles` | 41 px | `items`: 1-3 values shown as tiles. |
| `text` | 13 px | One line of small text: `label` followed by the value. |

`metric` and `gauge` accept an optional `color`; otherwise they turn green, yellow, and red at 75% and 90%.

### Gauge

```json
"gauge": { "label": "BLOCKED", "request": "stats", "value": "blocked", "max": "total", "format": "count" }
```

Shows `value / max` as a percentage ring. With `format: "temperature"` the ring shows the temperature and `max` is the full-scale value.

### Status

```json
"status": { "request": "info", "value": "status", "online": ["ok", "running", true] }
```

The app is ONLINE when every request succeeds and the value matches one entry of `online` (case-insensitive).

### List

```json
"list": { "title": "SESSIONS", "request": "sessions", "items": "data", "name": "user", "detail": "client", "state": "status" }
```

`items` points to an array or object. For each element, `name`, `detail`, and `state` are paths inside the element; for objects, an empty `name` uses the member key. `state` colors the row dot (`running`/`up`/`online` green, `stopped` grey, `down`/`error` red). Up to 16 items are shown.

## Limits and behavior

- Files up to 8 KB; up to 8 file apps, 4 requests, 4 headers, 4 settings, 8 widgets, and 16 values per app.
- Only the JSON members referenced by the app are kept in memory, so large responses are fine as long as the selected values are small.
- Requests time out after 6 seconds. Errors are shown in the app with an `R` retry.
- An invalid file still appears in the carousel with an INVALID status and the parse error, so mistakes are visible on the device.
