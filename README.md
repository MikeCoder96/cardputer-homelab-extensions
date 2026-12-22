<p align="center">
  <img src="https://raw.githubusercontent.com/MikeCoder96/cardputer-homelab/main/assets/logo.svg" alt="Cardputer Homelab Control" width="640">
</p>

<h1 align="center">HomeLab extensions</h1>

<p align="center">
  <strong>Every service and app of the Cardputer homelab firmware, in one place.</strong><br>
  Proxmox, OPNsense, OpenMediaVault, NUT, Maintenance, LED strip, Lab fan and WireGuard, plus JSON file apps and a guide to write your own.
</p>

<p align="center">
  <a href="https://github.com/MikeCoder96/cardputer-homelab-extensions/actions/workflows/build.yml"><img alt="Build" src="https://github.com/MikeCoder96/cardputer-homelab-extensions/actions/workflows/build.yml/badge.svg"></a>
  <img alt="Extension API" src="https://img.shields.io/badge/extension%20API-1-409CFF">
  <img alt="PlatformIO library" src="https://img.shields.io/badge/PlatformIO-library-FFB800">
  <img alt="License" src="https://img.shields.io/badge/license-MIT-8692A6">
</p>

<p align="center">
  <a href="#whats-inside">What's inside</a> ·
  <a href="#use-it-with-the-firmware">Use it</a> ·
  <a href="#create-an-extension">Create an extension</a> ·
  <a href="#create-a-file-app">Create a file app</a> ·
  <a href="#repository-layout">Layout</a>
</p>

---

The firmware, [`cardputer-homelab`](https://github.com/MikeCoder96/cardputer-homelab), is only the shell: Wi-Fi, the home carousel, Settings, the UI toolkit and the extension contract. Everything that talks to a service lives here, as a PlatformIO library the firmware pulls in at build time. Add, remove or write extensions without touching the firmware.

```mermaid
flowchart LR
  FW["<b>cardputer-homelab</b><br/>shell · UI · Settings · Wi-Fi"] -- "lib_deps" --> EX["<b>cardputer-homelab-extensions</b><br/>services · file apps"]
  EX -- "register at boot" --> FW
```

## What's inside

### Compiled extensions

Each folder holds the C++ module and its own README.

| Extension | Key | What it does |
| --- | --- | --- |
| [**Proxmox**](extensions/proxmox/) | `p` | Node and guest status; start, shut down, stop and reset guests; reboot or shut down the node |
| [**OPNsense**](extensions/opnsense/) | `o` | Uptime, load, temperature, memory, interfaces, gateways, firewall counters |
| [**OpenMediaVault**](extensions/omv/) | `m` | Storage ring, volume gauges with shares, disk temperatures |
| [**NUT UPS**](extensions/nut/) | `n` | Battery, load, power, input voltage and runtime from a NUT server |
| [**Maintenance**](extensions/maintenance/) | `x` | Dry-run, then shut down or reboot Proxmox, OPNsense and the Raspberry Pi in order |
| [**LED strip**](extensions/ledstrip/) | `l` | Power, brightness, colors and effects through an HTTP bridge |
| [**Lab fan**](extensions/labfan/) | `f` | Fan speed, UPS power and an editable power-to-speed curve |
| [**WireGuard**](extensions/wireguard/) | none | Background VPN client with a status shield in the header; configured in Settings |

WireGuard is a *background extension*: no carousel entry, only Settings fields and a task of its own.

### File apps

Read-only dashboards for any HTTP JSON API, described in one JSON file: no C++, no rebuild.

| App | What it shows |
| --- | --- |
| [**AdGuard Home**](apps/adguard-home/) | DNS query and blocking statistics |
| [**Home Assistant**](apps/home-assistant/) | API status and a few sensor states |
| [**Jellyfin**](apps/jellyfin/) | Server info, library counts and active sessions |

Format, installation and validation are in [`apps/README.md`](apps/README.md).

## Use it with the firmware

The firmware's `platformio.ini` already lists this repository:

```ini
lib_deps =
    https://github.com/MikeCoder96/cardputer-homelab-extensions.git#v1.0.0
```

`pio run` downloads it. Nothing else is needed to get every extension.

### Credentials

Static endpoints and tokens go in the firmware's git-ignored `include/secrets.h`. Copy the lines you need from [`secrets.example.h`](secrets.example.h); every macro is optional, and most values can also be edited on the device in Settings. Each extension's README lists its macros and Settings fields.

### Choose which extensions to build

Build everything by default. To build a subset, list the folder names in the firmware's `platformio.ini`:

```ini
custom_homelab_extensions =
    proxmox
    opnsense
    nut
```

The others are not compiled and use no flash. A name that does not exist stops the build and prints the valid ones. Folders are the ones under [`extensions/`](extensions/).

### Compatibility

The extension contract is versioned. The library refuses to build against a firmware that declares a different `HOMELAB_EXTENSION_API`.

| Library release | Extension API | Firmware |
| --- | --- | --- |
| `1.x` | `1` | Any revision whose `include/extensions/framework/service_extension.h` defines `HOMELAB_EXTENSION_API 1` |

### Work on it locally

Clone both repositories side by side and point the firmware at your checkout instead of GitHub:

```ini
lib_deps =
    symlink://../cardputer-homelab-extensions
```

Edits are picked up by the next `pio run`.

## Create an extension

### The quick way

```sh
python3 tools/new_extension.py my_service "MY SERVICE" y --order 60
pio run          # from the firmware repository
```

This creates `extensions/my_service/` with a header, a source file and a README from [`template/`](template/). The result is a working extension (a TCP reachability check with Host and Port in Settings) that shows up in the carousel at once. Replace the data and drawing code with your service.

### What an extension is

A folder `extensions/<id>/` with `<id>_extension.h` and `<id>_extension.cpp` that implements the `ServiceExtension` contract (`include/extensions/framework/service_extension.h` in the firmware) and registers itself. Nothing else changes: not the shell, not Settings, not the build.

```cpp
// extensions/my_service/my_service_extension.h
#pragma once
#include "extensions/framework/service_extension.h"

namespace my_service_extension {
extern const ServiceExtension extension;
}

// extensions/my_service/my_service_extension.cpp (end of the file)
#include "extensions/framework/extension_registry.h"

namespace my_service_extension {
// ... callbacks ...
const ServiceExtension extension = {"MY SERVICE", 'y', ui::rgb(0, 160, 255), status,
                                    draw_logo, initialize, open, draw, handle_key,
                                    settings_provider, tick};
HOMELAB_REGISTER_EXTENSION(extension, 60)
}  // namespace my_service_extension
```

### The descriptor

| Field | Requirement |
| --- | --- |
| `name` | Carousel title. Short enough for the 168 px card. |
| `shortcut` | Lowercase Home-screen key. Unique. Taken: `p o m n x l f s`, and `a h j` by the example file apps. |
| `accent` | Service color, `ui::rgb(r, g, b)`. |
| `status()` | A `ServiceStatus`. Network services return `network_service_status(checked, online)`. |
| `draw_logo(gfx, x, y)` | Draw the logo inside the 64x64 box at `(x, y)`. Do not clear or present. |
| `initialize()` | Optional. Warm the cache once after Wi-Fi connects. Runs on a background task, so it must not draw or touch other extensions. Keep it bounded. |
| `open()` | Reset to the first screen. Refresh only when there is no cached data. Do not draw. |
| `draw()` | Render with the `ui::` widgets, then `ui::present()`. |
| `handle_key(key)` | Return `true` when the key was consumed (the host redraws). Return `false` to let the host act: Esc goes Home. |
| `settings_provider` | Optional. Fill `ExtensionSettingField` entries and return the count, or `0` if `capacity` is too small. |
| `tick()` | Optional. Runs every Home-refresh interval (Settings, 1 to 60 s) while the screen is open; return `true` to redraw. Use short HTTP timeouts. |
| `tick_interval_ms()` | Optional. Overrides the tick interval, for example to animate a running operation. |
| `draw_header_badge`, `boot_wait` | Background extensions only; see below. |

The second argument of `HOMELAB_REGISTER_EXTENSION` is the carousel position: Proxmox 10, OPNsense 20, OpenMediaVault 30, NUT 40, Maintenance 45, LED strip 50, Lab fan 55, file apps 100, Settings 1000. Equal orders sort by name.

### Keys

The host normalizes input before calling `handle_key`:

| Physical input | Key code |
| --- | --- |
| Fn + arrows, or `;` `.` `,` `/` | `ext_key::kUp`, `kDown`, `kLeft`, `kRight` |
| `B`, Backspace, Left | `ext_key::kLeft`: back one level inside your screen. Unhandled, it does nothing. |
| Esc (the top-left key, no Fn) | `ext_key::kEscape`: if you return `false`, the host goes Home, so most extensions need no code for it. |
| Enter | `ext_key::kEnter` |
| Letters and digits | The lowercase character |

For text entry call `host::set_text_input(true)`: you then receive raw characters and Backspace as `ext_key::kBackspace`. Call `host::set_text_input(false)` when editing ends. Include `app/host.h` for `host::`.

### Drawing

Use `ui/ui.h`, never `M5Cardputer.Display` directly. Frames render off-screen and are pushed once, so nothing flickers.

- **Grid:** 240x135. Header 0 to 21, content from `ui::kContentTop` to `ui::kContentBottom`, footer from `ui::kFooterTop`, margin `ui::kMargin`.
- **Fonts:** `font_title()` headers, `font_body()` values, `font_small()` labels.
- **Colors:** `ui::color::*` and your accent. `level_color()`, `state_color()` and `temperature_color()` give semantic colors.
- **Widgets:** `header`, `header_pill`, `header_counter`, `footer`, `card`, `tile`, `metric`, `bar`, `slider`, `ring`, `button`, `row_highlight`, `scrollbar`, `banner`, `message`, `input_box`.
- **Blocking work:** call `ui::loading(title, accent, detail)` first so the user sees progress.
- **Overflow:** `ui::fit(text, max_width, font)` truncates; never let text overflow its column.

### Confirmations

Destructive actions go through the host:

```cpp
host::confirm({"RESTART", "my-service", "The service restarts.", "RESTART", on_confirm});
```

The host draws the dialog, handles `Y` and `N`, runs `on_confirm` after `Y` and redraws your screen. Do not build your own.

### Settings fields

Return fields from `settings_provider`; the Settings screen discovers them from the registry, grouped by category.

| Kind | How |
| --- | --- |
| Text | `{"CATEGORY", "Label", false, false, read, write}` |
| Secret | Second `false` stays; set `secret = true`: shown as `********`, masked while typed. Add `reveal_when_editing = true` to show the text while editing. |
| Read-only | `read_only = true`, for values compiled in from `secrets.h` |
| Slider | Set `min`, `max`, `step` and an optional `unit`. Left/Right edit it, values are written live, Esc restores. |
| Choice | Set `choices` and `choice_count` (for example `{"Off", "On"}`). `read`/`write` carry the index as text. |

Store values in your own `Preferences` namespace (use your id). Validate ports, intervals and enum values before storing them.

For compile-time defaults, either define `#ifndef HOMELAB_MY_HOST` fallbacks in your `.cpp` (the NUT extension does) or add them to `extensions/extension_config.h`, and list the macros in `secrets.example.h`.

### Background extensions

An extension with no screens (a VPN, a sync task) registers with `HOMELAB_REGISTER_BACKGROUND_EXTENSION(extension)`. It gets no carousel entry or shortcut, so `draw`, `open`, `handle_key`, `tick`, `status` and `draw_logo` stay `nullptr`. The shell calls `initialize()` once at boot, before Wi-Fi is up, so start your task there and let it wait for Wi-Fi itself. Its Settings fields appear after the carousel services'. Two optional hooks let it show up in the shell without the shell knowing about it:

- `draw_header_badge(gfx, x, baseline)` draws a small indicator to the right of the HOMELAB title and returns the width it used (`0` for nothing). WireGuard draws its shield this way.
- `boot_wait()` returns a "Connecting ..." text while the extension is still bringing something up, or `nullptr`. The shell waits for it (up to 20 s, any key skips) before the first service checks.

### Rules

- The firmware works on the local network. No cloud fallback.
- Never block indefinitely in `initialize()`, `open()` or a key handler. Network calls need timeouts and a failure text.
- A failed request leaves a usable screen with a retry path (`ui::message` plus an `R` hint).
- Avoid heap-heavy polling and large response buffers on the ESP32.
- Keep extensions independent: never reach into another extension's state.
- Handle Wi-Fi loss, HTTP and auth errors, malformed responses, empty lists and timeouts without crashing or leaving the screen blank.
- Do not rely on `lib/`-style static archives: this library links its objects directly (`libArchive: false`), which is what keeps self-registration working.

### Before you share it

1. `pio run` in the firmware builds with your extension.
2. Write the README (the scaffold made one): what it shows, requirements, Settings fields, keys, troubleshooting.
3. Add its macros to `secrets.example.h` if it has any.
4. Check it on the device: first open without settings, with a wrong host, with Wi-Fi off, and with the service down.

Open a pull request ([`CONTRIBUTING.md`](CONTRIBUTING.md)), or keep a private extension in your fork: any folder under `extensions/` is built.

## Create a file app

When the service only needs a read-only dashboard from an HTTP GET JSON API, skip C++: write one JSON file.

| | File app | Compiled extension |
| --- | --- | --- |
| What you write | One JSON file | A C++ folder |
| Install | Copy to `/apps/` on the SD card, or to the firmware's `data/apps/` and `pio run -t uploadfs` | Add the folder and rebuild |
| Can do | Read-only dashboards | Actions, custom screens, any protocol |
| Guide | [`apps/README.md`](apps/README.md) | This page |

Validate and preview before installing:

```sh
python3 tools/validate_app.py apps/jellyfin/jellyfin.json
python3 tools/validate_app.py apps/jellyfin/jellyfin.json --fetch --set api_key=...
```

To have an AI assistant write the app, paste [`apps/AI_PROMPT.md`](apps/AI_PROMPT.md) into ChatGPT, Claude or Gemini and describe the service. Coding agents working in this repository read [`AGENTS.md`](AGENTS.md).

## Repository layout

```text
extensions/
  <id>/                  one folder per extension: header, source, README
  assets/                shared logo bitmaps
  extension_config.h     defaults for the static endpoints (from secrets.h)
  api_check.cpp          refuses to build against a different extension API
apps/
  <id>/                  one folder per file app: JSON and README
  app.schema.json        JSON schema of a file app
  AI_PROMPT.md           prompt to have an assistant write one
template/                starting point used by tools/new_extension.py
tools/
  new_extension.py       scaffold a new extension
  validate_app.py        validate and preview a file app
library.json             PlatformIO library manifest
extra_script.py          extension selection and build settings
secrets.example.h        every credential macro, with placeholders
```

## License

[MIT](LICENSE). The WireGuard extension builds on [`esp_wireguard`](https://github.com/trombik/esp_wireguard) (BSD-3-Clause), vendored with local changes documented in [`extensions/wireguard/esp_wireguard/README.md`](extensions/wireguard/esp_wireguard/README.md).

Built with [Claude](https://claude.com) (Anthropic) through Claude Code; commits made with Claude carry a `Co-authored-by` trailer.
