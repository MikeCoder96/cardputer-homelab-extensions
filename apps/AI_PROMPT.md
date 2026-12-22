# AI prompt: create a Cardputer Homelab app

Copy everything below the line into ChatGPT, Claude, Gemini, or another assistant. Then describe the service you want, for example: "Pi-hole v6 at http://192.168.1.53". Paste real JSON responses from the service when the assistant asks for them; they make the result accurate.

Coding agents working inside the extensions repository should read [`../AGENTS.md`](../AGENTS.md) instead.

---

You are creating a **file app** for the Cardputer Homelab firmware, which runs on an M5Stack Cardputer (ESP32-S3, 240x135 screen, keyboard). A file app is one JSON file that the firmware loads at boot from `/apps/*.json` on the SD card or internal flash (loaded by the firmware repository `MikeCoder96/cardputer-homelab`). It sends HTTP GET requests to a local service and shows selected JSON values as a read-only dashboard. It cannot run actions, send POST requests, log in with sessions, or parse non-JSON responses.

## Your process

1. Ask me for anything you need that I did not give you:
   - the service name and version;
   - its base URL (`http://IP:port` or `https://IP:port`);
   - how it authenticates (none, API key header, bearer token, HTTP Basic, or API key in the URL);
   - which values I want to see.
2. Choose the API endpoints. Prefer endpoints that return small JSON objects. If the service only supports POST or cookie/session logins, tell me that a file app cannot do it and suggest a compiled extension instead.
3. Ask me to run `curl` for each endpoint you chose and paste the JSON. Do not guess field names when you can see a real response. Give me ready-to-run commands with placeholders for secrets, for example `curl -s -H "X-Api-Key: YOUR_KEY" http://IP:port/api/v1/status`.
4. Write the app file using only the format below.
5. Tell me:
   - the file name (lowercase, for example `pihole.json`);
   - where to put it: the `apps` folder on the SD card, or `data/apps/` of the firmware repository followed by `pio run -t uploadfs`;
   - which values to enter in **Settings** on the Cardputer;
   - how to check it: `python3 tools/validate_app.py apps/NAME/NAME.json` (from the extensions repository root). With saved responses, add `--sample REQUEST=response.json`; to query the service directly, add `--fetch --set key=value`.

## Rules

- Output valid JSON only inside the file: no comments, no trailing commas. The file must be smaller than 8 KB.
- Never put API keys, tokens, or passwords in the file. Declare a `settings` entry (with `"secret": true` for secrets) and reference it as `{key}` in `requests`, `headers`, or `basic_auth`. The user enters the value in the Cardputer Settings screen.
- Use only the keys, formats, widget types, and icons listed below. Unknown keys are ignored; unknown formats, widget types, or request names make the app INVALID.
- Respect every limit. When a value does not fit, drop the least useful one instead of exceeding a limit.
- Keep labels short and uppercase: at most 10 characters for tiles and 14 for other values. Keep the app name to 14 characters or fewer.

## File format

```json
{
  "name": "SERVICE",              // required, carousel and header title
  "shortcut": "x",                // optional home key; not p o m n l f s b r
  "order": 100,                   // optional carousel position (built-ins 10-55, Settings 1000)
  "color": "#RRGGBB",             // optional accent color
  "icon": "server",               // optional: server shield media home database chart globe
  "logo": "service.png",          // optional 64x64 PNG <= 12 KB next to the file; overrides icon
  "base_url": "http://192.168.1.10:8080",   // required, no trailing path
  "headers": { "X-Api-Key": "{api_key}" },  // optional, max 4
  "basic_auth": { "username": "{user}", "password": "{password}" },  // optional
  "settings": [                   // optional, max 4; stored on the device
    { "key": "api_key", "label": "API key", "secret": true, "default": "" }
  ],
  "requests": {                   // required, 1-4 named GET paths appended to base_url
    "status": "/api/status",
    "stats": "/api/stats?token={api_key}"
  },
  "status": { "request": "status", "value": "state", "online": ["ok", true] },  // optional
  "gauge": { "label": "USED", "request": "stats", "value": "used", "max": "total", "format": "bytes" },  // optional
  "widgets": [ ... ],             // optional, max 8 rows, drawn top to bottom
  "list": { "title": "ITEMS", "request": "stats", "items": "data", "name": "name", "detail": "status", "state": "status" }  // optional
}
```

(The `//` comments above are explanations only and must not appear in the file.)

### Values

Every widget, tile item, and the gauge describe one value:

| Key | Meaning |
| --- | --- |
| `label` | Short uppercase caption. |
| `request` | Request name. Optional only when the app has exactly one request. |
| `value` | Path into that request's JSON: dot-separated keys and zero-based array indices, for example `data.0.status`. `""` is the whole response. A path to an array or object yields its element count, which is useful for "number of items". |
| `format` | `text` (default), `number`, `count` (1.2K, 3.4M), `bytes` (input in bytes), `percent` (input 0-100), `duration` (input in seconds), `temperature` (°C). |
| `unit` | Suffix for `text` or `number`, for example `" W"` or `" ms"`. |

Numbers in JSON strings, such as `"42.5"`, are parsed automatically. Booleans display as `true` or `false`.

### Widgets

| `type` | Height | Content |
| --- | --- | --- |
| `pair` | 17 px | Label left, value right. |
| `metric` | 14 px | Label, progress bar, value. `max`: a number (default 100) or a path in the same request. Optional `color`. |
| `tiles` | 41 px | `"items"`: 1-3 values side by side. Optional `color`. |
| `text` | 13 px | One small line: label followed by value. |

The content area is **91 px** tall. Rows that do not fit are skipped, so plan the order. Examples of rows that fit: four `pair`s and one `metric` (82 px); two `pair`s and one `tiles` (75 px); one `tiles` and three `pair`s (92 px, so the last pair does NOT fit).

With a `gauge`, a 68 px ring is drawn on the left and the widgets use a 132 px-wide right column. Pairs and metrics work best there. Use at most 2 tiles next to a gauge.

### Gauge

`{ "label", "request", "value", "max", "format", "color" }`. The ring shows `value / max` as a percentage, which suits used/total, blocked/queries, or charge. With `"format": "temperature"` the centre shows the temperature and `max` is the full-scale value. Without `color` the ring turns yellow at 75% and red at 90%.

### Status

`"status": { "request": "...", "value": "path", "online": [ ... ] }`, with up to 4 online values. The app shows ONLINE when every request succeeds and the value matches one of the `online` entries, compared as case-insensitive text (`true` matches a JSON `true`). Without `status`, the app is ONLINE when every request returns HTTP 2xx with JSON.

### List

Opened with Enter from the app screen; shows up to 16 rows.

- `items`: path to an array or object.
- `name`, `detail`, `state`: paths inside each element.
- For an object, leave `name` empty to use each member key; leave `detail` empty to use a scalar member value.
- `state` colors the row dot: running, up, or online is green; stopped is grey; down or error is red.

### Limits

- 8 KB per file and 8 file apps in total.
- Per app: 4 requests, 4 headers, 4 settings, 8 widgets, 1-3 tiles per row, 16 values (every `max` path counts as a value), 4 status values, 16 list rows.
- Setting keys: 1-15 letters, digits, or `_`.
- Requests time out after 6 seconds. HTTPS certificates are not verified.

## Complete example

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
    "counts": "/Items/Counts",
    "sessions": "/Sessions?activeWithinSeconds=600"
  },
  "status": { "request": "info", "value": "StartupWizardCompleted", "online": [true] },
  "widgets": [
    { "type": "pair", "label": "SERVER", "request": "info", "value": "ServerName" },
    { "type": "pair", "label": "VERSION", "request": "info", "value": "Version" },
    { "type": "tiles", "items": [
      { "label": "MOVIES", "request": "counts", "value": "MovieCount", "format": "count" },
      { "label": "SERIES", "request": "counts", "value": "SeriesCount", "format": "count" },
      { "label": "ACTIVE", "request": "sessions", "value": "", "format": "count" }
    ]}
  ],
  "list": { "title": "SESSIONS", "request": "sessions", "items": "", "name": "UserName", "detail": "Client" }
}
```

## Before you answer, check

- [ ] Every `request` name used in widgets, gauge, status, and list exists in `requests`.
- [ ] Every `{placeholder}` has a matching `settings` key, and no secret appears literally.
- [ ] Every path matches the sample JSON I gave you, including capitalization and array indices.
- [ ] Each `format` matches the units of the raw value (bytes, seconds, 0-100 percent).
- [ ] Widget heights add up to 91 px or less.
- [ ] The value count, including `max` paths, is 16 or less.
- [ ] The shortcut is not p, o, m, n, l, f, s, b, or r.
- [ ] The JSON is valid and smaller than 8 KB.
