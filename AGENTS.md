# Instructions for AI agents

This repository is a PlatformIO library of service extensions and file apps for the Cardputer homelab firmware (`MikeCoder96/cardputer-homelab`, an M5Stack Cardputer, ESP32-S3, 240x135 display). The firmware is only the shell; everything that talks to a service lives here. Choose the right kind before writing anything.

| Need | Build | Guide |
| --- | --- | --- |
| Read-only dashboard from an HTTP GET JSON API (status, counters, usage, lists) | **File app**: one JSON file, no rebuild | [`apps/README.md`](apps/README.md), [`apps/app.schema.json`](apps/app.schema.json) |
| Actions (start, stop, toggle), POST or session logins, non-JSON protocols, custom screens | **Compiled extension**: a folder in `extensions/<id>/` | [`README.md`](README.md#create-an-extension) |

## Creating a file app

1. Read `apps/README.md` and `apps/app.schema.json`. Use `apps/*/*.json` as templates.
2. Get real JSON responses for the endpoints you plan to use, from the user or with `curl` if you can reach the service. Do not guess field names.
3. Write the app to `apps/<id>/<id>.json` with a `README.md` beside it. Reusable apps must not contain local addresses or credentials.
4. Validate it, and preview it whenever possible:

   ```sh
   python3 tools/validate_app.py apps/<id>/<id>.json
   python3 tools/validate_app.py apps/<id>/<id>.json --sample stats=stats.json
   python3 tools/validate_app.py apps/<id>/<id>.json --fetch --set api_key=...
   ```

   Fix every error. Treat "does not fit on screen" and "path is not present" warnings as bugs.
5. To install it, the user copies it to `/apps/` on the SD card, or to the firmware's `data/apps/` and runs `pio run -t uploadfs` there.

Credentials never go in the JSON. Declare a `settings` entry with `"secret": true` and reference it as `{key}`.

## Creating a compiled extension

```sh
python3 tools/new_extension.py <id> "NAME" <shortcut> --order <n>
```

then follow [`README.md`](README.md#create-an-extension):

- The module is `extensions/<id>/<id>_extension.h` and `.cpp`, implementing `ServiceExtension` and registered with `HOMELAB_REGISTER_EXTENSION(extension, order)` (or `HOMELAB_REGISTER_BACKGROUND_EXTENSION`) at the end of the `.cpp`.
- Draw only with the `ui::` toolkit. Use `host::confirm` for destructive actions.
- Keep settings in the extension's own `Preferences` namespace. Static defaults are `#ifndef` macros; list them in `secrets.example.h`.
- Do not edit the firmware, the Settings screen or other extensions to add a service. If the contract itself must change, that is a firmware change plus a bump of `HOMELAB_EXTENSION_API`.
- Write the extension's `README.md` from its source: shortcut, order, screens, endpoints, Settings fields, keys, errors.

## Repository rules

- To build, you need the firmware checked out next to this repository and `lib_deps = symlink://../cardputer-homelab-extensions` in its `platformio.ini`. Run `pio run` there after every change. Flash with `pio run -t upload` only when the user asks, and report the command and its result.
- Do not claim on-device behavior from a compile alone.
- Never print, paste or commit values from `include/secrets.h`. Add placeholders only to `secrets.example.h`.
- The device works on the local network only. No cloud services.
- Handle Wi-Fi loss, HTTP and auth errors, malformed responses, empty lists and timeouts without crashing or leaving the screen blank.
- Keep the documentation in step with the code: an extension's README, the table in `README.md`, and `secrets.example.h`.
