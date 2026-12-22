#!/usr/bin/env python3
"""Validate and preview Cardputer Homelab file apps (apps/<id>/<id>.json).

Checks the same rules and limits as the firmware loader (src/extensions/file_apps/file_apps.cpp in MikeCoder96/cardputer-homelab),
plus layout and credential hygiene warnings. Optionally resolves every value
against sample responses or live requests and prints what the device would show.

Usage (run from the root of the extensions repository):
  python3 tools/validate_app.py APP.json [APP.json ...]
  python3 tools/validate_app.py APP.json --sample info=info.json --sample counts=counts.json
  python3 tools/validate_app.py APP.json --fetch --set api_key=SECRET

Exit status: 0 when every file is valid, 1 otherwise. Warnings do not fail.
"""

from __future__ import annotations

import argparse
import json
import math
import re
import ssl
import sys
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

MAX_FILE_BYTES = 8 * 1024
MAX_LOGO_BYTES = 12 * 1024
MAX_REQUESTS = 4
MAX_HEADERS = 4
MAX_SETTINGS = 4
MAX_WIDGETS = 8
MAX_VALUES = 16
MAX_TILES = 3
MAX_ONLINE_VALUES = 4
MAX_LIST_ITEMS = 16
FORMATS = {"text", "number", "count", "bytes", "percent", "duration", "temperature"}
ICONS = {"server", "shield", "media", "home", "database", "chart", "globe"}
WIDGET_HEIGHTS = {"pair": 17, "metric": 14, "tiles": 41, "text": 13}
CONTENT_HEIGHT = 91  # rows from y=29 while y + height <= 120
RESERVED_SHORTCUTS = {"p": "Proxmox", "o": "OPNsense", "m": "OpenMediaVault", "n": "NUT",
                      "l": "LED strip", "f": "Lab fan", "s": "Settings", "b": "back navigation",
                      "r": "refresh"}
KNOWN_KEYS = {"$schema", "name", "shortcut", "order", "color", "icon", "logo", "base_url",
              "headers", "basic_auth", "settings", "requests", "status", "gauge", "widgets", "list"}
VALUE_KEYS = {"label", "request", "value", "format", "unit"}
PLACEHOLDER = re.compile(r"\{([A-Za-z0-9_]+)\}")
MISSING = object()


class Report:
    def __init__(self, name: str) -> None:
        self.name = name
        self.errors: list[str] = []
        self.warnings: list[str] = []

    def error(self, message: str) -> None:
        self.errors.append(message)

    def warn(self, message: str) -> None:
        self.warnings.append(message)


# ------------------------------------------------------------------ values

def resolve(node: Any, path: str) -> Any:
    if path == "":
        return node
    for segment in path.split("."):
        if node is MISSING or node is None:
            return MISSING
        if segment.isdigit():
            index = int(segment)
            node = node[index] if isinstance(node, list) and index < len(node) else MISSING
        else:
            node = node.get(segment, MISSING) if isinstance(node, dict) else MISSING
    return node


def scalar_text(value: Any) -> str:
    if value is MISSING or value is None:
        return ""
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, (list, dict)):
        return str(len(value))
    if isinstance(value, float) and value.is_integer():
        return str(int(value))
    return str(value)


def numeric(value: Any) -> float:
    if value is MISSING or value is None:
        return math.nan
    if isinstance(value, bool):
        return 1.0 if value else 0.0
    if isinstance(value, (int, float)):
        return float(value)
    if isinstance(value, (list, dict)):
        return float(len(value))
    match = re.match(r"\s*[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?", str(value))
    return float(match.group(0)) if match else math.nan


def fmt_count(value: float) -> str:
    if value >= 1_000_000:
        return f"{value / 1_000_000:.1f}M"
    if value >= 10_000:
        return f"{value / 1000:.1f}K"
    return str(int(value))


def fmt_bytes(value: float) -> str:
    units = "BKMGTP"
    unit = 0
    while value >= 1024 and unit + 1 < len(units):
        value /= 1024
        unit += 1
    decimals = 0 if unit == 0 or value >= 100 else 1
    return f"{value:.{decimals}f}{units[unit]}"


def fmt_duration(seconds: float) -> str:
    minutes = int(seconds) // 60
    hours, days = minutes // 60, minutes // 1440
    if days:
        return f"{days}d {hours % 24}h"
    if hours:
        return f"{hours}h {minutes % 60}m"
    return f"{minutes}m"


def format_value(spec: dict, raw: Any) -> str:
    if raw is MISSING or raw is None:
        return "-"
    text = scalar_text(raw)
    number = numeric(raw)
    fmt = spec.get("format", "text")
    unit = spec.get("unit", "")
    known = not math.isnan(number)
    if fmt == "text":
        return text + unit
    if fmt == "number":
        if not known:
            return text + unit
        if abs(number - round(number)) < 0.05:
            return f"{round(number)}{unit}"
        return f"{number:.{2 if abs(number) < 10 else 1}f}{unit}"
    if fmt == "count":
        return fmt_count(max(0.0, number)) if known else text
    if fmt == "bytes":
        return fmt_bytes(max(0.0, number)) if known else text
    if fmt == "percent":
        return f"{number:.{1 if number < 10 else 0}f}%" if known else text
    if fmt == "duration":
        return fmt_duration(max(0.0, number)) if known else text
    if fmt == "temperature":
        return f"{number:.1f}°C" if known else text
    return text


# ------------------------------------------------------------------ checks

def check_value(report: Report, app: dict, spec: Any, where: str, values: list) -> None:
    if not isinstance(spec, dict):
        report.error(f"{where}: must be an object")
        return
    requests = app.get("requests") if isinstance(app.get("requests"), dict) else {}
    request = spec.get("request")
    if request is None:
        if len(requests) != 1:
            report.error(f"{where}: 'request' is required when the app has {len(requests)} requests")
    elif request not in requests:
        report.error(f"{where}: unknown request '{request}'")
    if "value" not in spec:
        report.warn(f"{where}: no 'value' path; the whole response is used")
    elif not isinstance(spec["value"], str):
        report.error(f"{where}: 'value' must be a string path")
    fmt = spec.get("format", "text")
    if fmt not in FORMATS:
        report.error(f"{where}: unknown format '{fmt}' (use {', '.join(sorted(FORMATS))})")
    if len(str(spec.get("label", ""))) > 14:
        report.warn(f"{where}: label longer than 14 characters will be truncated")
    for key in spec:
        if key not in VALUE_KEYS | {"type", "max", "color", "items"}:
            report.warn(f"{where}: unknown key '{key}' is ignored")
    values.append(spec)


def check_max(report: Report, spec: dict, where: str, values: list) -> None:
    maximum = spec.get("max")
    if maximum is None:
        return
    if isinstance(maximum, bool) or not isinstance(maximum, (int, float, str)):
        report.error(f"{where}: 'max' must be a number or a path string")
    elif isinstance(maximum, (int, float)) and maximum <= 0:
        report.error(f"{where}: 'max' must be greater than 0")
    elif isinstance(maximum, str):
        values.append({"request": spec.get("request"), "value": maximum, "format": spec.get("format", "text")})


def check_color(report: Report, value: Any, where: str) -> None:
    if value is not None and not (isinstance(value, str) and re.fullmatch(r"#[0-9A-Fa-f]{6}", value)):
        report.error(f"{where}: color must look like #RRGGBB")


def check_app(path: Path) -> tuple[Report, dict | None]:
    report = Report(str(path))
    data = path.read_bytes()
    if len(data) > MAX_FILE_BYTES:
        report.error(f"file is {len(data)} bytes; the firmware reads at most {MAX_FILE_BYTES}")
    try:
        app = json.loads(data)
    except json.JSONDecodeError as error:
        report.error(f"JSON syntax: {error}")
        return report, None
    if not isinstance(app, dict):
        report.error("top level must be an object")
        return report, None

    for key in app:
        if key not in KNOWN_KEYS:
            report.warn(f"unknown top-level key '{key}' is ignored")

    name = app.get("name")
    if not isinstance(name, str) or not name:
        report.error("'name' is required")
    elif len(name) > 14:
        report.warn("'name' longer than 14 characters may be shrunk or truncated on screen")

    base_url = app.get("base_url")
    if not isinstance(base_url, str) or not re.match(r"^https?://[^/]+", base_url or ""):
        report.error("'base_url' must start with http:// or https://")

    shortcut = app.get("shortcut")
    if shortcut is not None:
        if not isinstance(shortcut, str) or len(shortcut) != 1 or not shortcut.isalnum():
            report.error("'shortcut' must be one letter or digit")
        elif shortcut.lower() in RESERVED_SHORTCUTS:
            report.error(f"'shortcut' '{shortcut}' is used by {RESERVED_SHORTCUTS[shortcut.lower()]}")

    order = app.get("order")
    if order is not None and (isinstance(order, bool) or not isinstance(order, int)):
        report.error("'order' must be an integer")
    check_color(report, app.get("color"), "'color'")
    if "icon" in app and app["icon"] not in ICONS:
        report.warn(f"unknown icon '{app['icon']}'; the first letter of the name is shown")
    if "logo" in app:
        logo = path.parent / str(app["logo"])
        if not str(app["logo"]).lower().endswith(".png"):
            report.error("'logo' must be a .png file")
        elif not logo.exists():
            report.warn(f"logo '{logo.name}' is not next to the app file")
        elif logo.stat().st_size > MAX_LOGO_BYTES:
            report.error(f"logo is {logo.stat().st_size} bytes; maximum is {MAX_LOGO_BYTES}")

    settings = app.get("settings", [])
    setting_keys: set[str] = set()
    if not isinstance(settings, list):
        report.error("'settings' must be an array")
        settings = []
    if len(settings) > MAX_SETTINGS:
        report.error(f"too many settings ({len(settings)}); maximum is {MAX_SETTINGS}")
    for index, setting in enumerate(settings):
        key = setting.get("key", "") if isinstance(setting, dict) else ""
        if not re.fullmatch(r"[A-Za-z0-9_]{1,15}", str(key)):
            report.error(f"settings[{index}]: 'key' must be 1-15 letters, digits, or _")
        setting_keys.add(str(key))
        if isinstance(setting, dict) and setting.get("default") and setting.get("secret"):
            report.warn(f"settings[{index}]: secret setting has a default; never ship real credentials")

    def check_placeholders(text: str, where: str) -> None:
        for key in PLACEHOLDER.findall(text):
            if key not in setting_keys:
                report.error(f"{where}: placeholder {{{key}}} has no matching setting")

    headers = app.get("headers", {})
    if not isinstance(headers, dict):
        report.error("'headers' must be an object")
        headers = {}
    if len(headers) > MAX_HEADERS:
        report.error(f"too many headers ({len(headers)}); maximum is {MAX_HEADERS}")
    for header, value in headers.items():
        check_placeholders(str(value), f"header '{header}'")
        if not PLACEHOLDER.search(str(value)) and len(str(value)) >= 16:
            report.warn(f"header '{header}' looks like a literal credential; use a secret setting")

    basic = app.get("basic_auth")
    if basic is not None:
        if not isinstance(basic, dict) or "username" not in basic or "password" not in basic:
            report.error("'basic_auth' needs 'username' and 'password'")
        else:
            check_placeholders(str(basic["username"]), "basic_auth.username")
            check_placeholders(str(basic["password"]), "basic_auth.password")
            if not PLACEHOLDER.search(str(basic["password"])):
                report.warn("basic_auth.password is literal; use a secret setting")

    requests = app.get("requests")
    if not isinstance(requests, dict) or not requests:
        report.error("'requests' needs at least one named path")
        requests = {}
    if len(requests) > MAX_REQUESTS:
        report.error(f"too many requests ({len(requests)}); maximum is {MAX_REQUESTS}")
    for request, request_path in requests.items():
        if not isinstance(request_path, str) or not request_path.startswith("/"):
            report.error(f"request '{request}': path must start with /")
        else:
            check_placeholders(request_path, f"request '{request}'")

    values: list = []
    status = app.get("status")
    if status is not None:
        if not isinstance(status, dict):
            report.error("'status' must be an object")
        else:
            request = status.get("request")
            if request is None and len(requests) != 1:
                report.error("status: 'request' is required when the app has several requests")
            elif request is not None and request not in requests:
                report.error(f"status: unknown request '{request}'")
            online = status.get("online")
            if not isinstance(online, list) or not online:
                report.error("status: 'online' must list the values that mean online")
            elif len(online) > MAX_ONLINE_VALUES:
                report.warn(f"status: only the first {MAX_ONLINE_VALUES} online values are used")

    gauge = app.get("gauge")
    if gauge is not None:
        check_value(report, app, gauge, "gauge", values)
        if isinstance(gauge, dict):
            check_max(report, gauge, "gauge", values)
            check_color(report, gauge.get("color"), "gauge.color")

    widgets = app.get("widgets", [])
    if not isinstance(widgets, list):
        report.error("'widgets' must be an array")
        widgets = []
    if len(widgets) > MAX_WIDGETS:
        report.error(f"too many widgets ({len(widgets)}); maximum is {MAX_WIDGETS}")
    height = 0
    for index, widget in enumerate(widgets):
        where = f"widgets[{index}]"
        if not isinstance(widget, dict):
            report.error(f"{where}: must be an object")
            continue
        kind = widget.get("type", "pair")
        if kind not in WIDGET_HEIGHTS:
            report.error(f"{where}: unknown type '{kind}' (use pair, metric, tiles, text)")
            continue
        check_color(report, widget.get("color"), f"{where}.color")
        if kind == "tiles":
            items = widget.get("items")
            if not isinstance(items, list) or not 1 <= len(items) <= MAX_TILES:
                report.error(f"{where}: tiles need 1-{MAX_TILES} items")
                items = []
            for item_index, item in enumerate(items):
                check_value(report, app, item, f"{where}.items[{item_index}]", values)
        else:
            check_value(report, app, widget, where, values)
            if kind == "metric":
                check_max(report, widget, where, values)
        height += WIDGET_HEIGHTS[kind]
        if height > CONTENT_HEIGHT:
            report.warn(f"{where}: does not fit on screen ({height} of {CONTENT_HEIGHT} px) and is skipped")
    if gauge is not None and any(isinstance(w, dict) and w.get("type") == "tiles" and
                                 len(w.get("items", [])) == 3 for w in widgets):
        report.warn("three tiles next to a gauge share 132 px; values may be truncated")

    if len(values) > MAX_VALUES:
        report.error(f"{len(values)} values (including max paths); maximum is {MAX_VALUES}")

    listing = app.get("list")
    if listing is not None:
        if not isinstance(listing, dict) or "items" not in listing:
            report.error("list: 'items' path is required")
        else:
            request = listing.get("request")
            if request is None and len(requests) != 1:
                report.error("list: 'request' is required when the app has several requests")
            elif request is not None and request not in requests:
                report.error(f"list: unknown request '{request}'")

    if not widgets and gauge is None and listing is None:
        report.warn("the app shows nothing; add widgets, a gauge, or a list")
    return report, app


# ------------------------------------------------------------------ preview

def fetch(app: dict, settings: dict[str, str]) -> dict[str, Any]:
    def substitute(text: str) -> str:
        return PLACEHOLDER.sub(lambda match: settings.get(match.group(1), match.group(0)), text)

    context = ssl._create_unverified_context()  # the firmware does not verify certificates
    responses: dict[str, Any] = {}
    for name, path in app["requests"].items():
        url = substitute(app["base_url"].rstrip("/") + path)
        request = urllib.request.Request(url, headers={k: substitute(v) for k, v in app.get("headers", {}).items()})
        if "basic_auth" in app:
            import base64
            pair = f"{substitute(app['basic_auth']['username'])}:{substitute(app['basic_auth']['password'])}"
            request.add_header("Authorization", "Basic " + base64.b64encode(pair.encode()).decode())
        try:
            with urllib.request.urlopen(request, timeout=6, context=context) as response:
                responses[name] = json.load(response)
        except urllib.error.HTTPError as error:
            responses[name] = MISSING
            print(f"  request {name}: HTTP {error.code}")
        except Exception as error:  # noqa: BLE001 - report any transport failure
            responses[name] = MISSING
            print(f"  request {name}: {type(error).__name__}: {error}")
    return responses


def preview(app: dict, responses: dict[str, Any]) -> None:
    only = next(iter(app["requests"])) if len(app["requests"]) == 1 else None

    def value_of(spec: dict) -> Any:
        response = responses.get(spec.get("request") or only, MISSING)
        return MISSING if response is MISSING else resolve(response, spec.get("value", ""))

    def fraction(spec: dict) -> float:
        number = numeric(value_of(spec))
        maximum = spec.get("max", 100)
        if isinstance(maximum, str):
            maximum = numeric(value_of({**spec, "value": maximum}))
        return 0.0 if math.isnan(number) or not maximum or math.isnan(maximum) else max(0.0, min(1.0, number / maximum))

    print(f"  {app['name']}")
    status = app.get("status")
    failed = [name for name in app["requests"] if responses.get(name, MISSING) is MISSING]
    if status:
        actual = scalar_text(value_of(status)).lower()
        matched = actual in {scalar_text(v).lower() for v in status["online"][:MAX_ONLINE_VALUES]}
        print(f"  status: {'ONLINE' if matched and not failed else 'ERROR'} (value '{actual}')")
    else:
        print(f"  status: {'ERROR' if failed else 'ONLINE'}")
    if "gauge" in app:
        gauge = app["gauge"]
        print(f"  gauge  {gauge.get('label', '')}: {fraction(gauge) * 100:.0f}%  ({format_value(gauge, value_of(gauge))})")
    for widget in app.get("widgets", []):
        kind = widget.get("type", "pair")
        if kind == "tiles":
            tiles = "  |  ".join(f"{t.get('label', '')} {format_value(t, value_of(t))}" for t in widget["items"])
            print(f"  tiles  {tiles}")
        elif kind == "metric":
            print(f"  metric {widget.get('label', '')}: {format_value(widget, value_of(widget))}  bar {fraction(widget) * 100:.0f}%")
        else:
            print(f"  {kind:<6} {widget.get('label', '')}: {format_value(widget, value_of(widget))}")
    listing = app.get("list")
    if listing:
        response = responses.get(listing.get("request") or only, MISSING)
        items = MISSING if response is MISSING else resolve(response, listing["items"])
        entries = list(items.items()) if isinstance(items, dict) else \
            [(str(i + 1), v) for i, v in enumerate(items)] if isinstance(items, list) else []
        print(f"  list   {listing.get('title', app['name'])}: {len(entries)} items (shows {min(len(entries), MAX_LIST_ITEMS)})")
        for key, element in entries[:5]:
            name = key if not listing.get("name") else scalar_text(resolve(element, listing["name"]))
            detail = scalar_text(element) if not listing.get("detail") and not isinstance(element, dict) else \
                scalar_text(resolve(element, listing.get("detail", "")))
            state = scalar_text(resolve(element, listing["state"])) if listing.get("state") else ""
            print(f"         - {name}  {detail}  {state}".rstrip())
    missing = [spec.get("value") for spec in
               [app.get("gauge")] + [w for w in app.get("widgets", []) if w.get("type") != "tiles"] +
               [t for w in app.get("widgets", []) if w.get("type") == "tiles" for t in w["items"]]
               if spec and value_of(spec) is MISSING and responses.get(spec.get("request") or only, MISSING) is not MISSING]
    for path in missing:
        print(f"  warning: path '{path}' is not present in the response")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("apps", nargs="+", type=Path, help="app JSON files")
    parser.add_argument("--sample", action="append", default=[], metavar="REQUEST=FILE",
                        help="sample response for a request name (repeatable)")
    parser.add_argument("--fetch", action="store_true", help="send the app's requests from this computer")
    parser.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                        help="setting value for {KEY} placeholders when fetching (repeatable)")
    args = parser.parse_args()

    failed = False
    for path in args.apps:
        report, app = check_app(path)
        state = "INVALID" if report.errors else "OK"
        print(f"{state}  {path}")
        for message in report.errors:
            print(f"  error: {message}")
        for message in report.warnings:
            print(f"  warning: {message}")
        failed = failed or bool(report.errors)
        if report.errors or app is None or not (args.sample or args.fetch):
            continue
        if args.fetch:
            settings = {k: v for k, _, v in (item.partition("=") for item in args.set)}
            for setting in app.get("settings", []):
                settings.setdefault(setting["key"], setting.get("default", ""))
            responses = fetch(app, settings)
        else:
            responses = {name: MISSING for name in app["requests"]}
            for item in args.sample:
                name, _, file = item.partition("=")
                responses[name] = json.loads(Path(file).read_text())
        preview(app, responses)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
