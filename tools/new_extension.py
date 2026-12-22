#!/usr/bin/env python3
"""Create a new extension from template/.

    python3 tools/new_extension.py my_service "MY SERVICE" y
    python3 tools/new_extension.py my_service "MY SERVICE" y --order 60

Writes extensions/<id>/<id>_extension.h, <id>_extension.cpp and README.md. The result is a working
extension (a TCP reachability check): build the firmware and it appears in the carousel.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Home-screen keys taken by the extensions in this repository and by the firmware (Settings).
TAKEN = {"p": "Proxmox", "o": "OPNsense", "m": "OpenMediaVault", "n": "NUT", "x": "Maintenance",
         "l": "LED strip", "f": "Lab fan", "s": "Settings", "a": "AdGuard Home (example app)",
         "h": "Home Assistant (example app)", "j": "Jellyfin (example app)"}

TEMPLATES = {
    "extension.h.in": "{id}_extension.h",
    "extension.cpp.in": "{id}_extension.cpp",
    "README.md.in": "README.md",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("id", help="folder and namespace name: lowercase letters, digits, underscores")
    parser.add_argument("name", help="carousel title, upper case, short (it must fit a 168 px card)")
    parser.add_argument("shortcut", help="one lowercase letter or digit for the Home screen")
    parser.add_argument("--order", type=int, default=100, help="carousel position (default 100)")
    args = parser.parse_args()

    if not re.fullmatch(r"[a-z][a-z0-9_]{1,23}", args.id):
        sys.exit("id: use 2-24 lowercase letters, digits or underscores, starting with a letter")
    if not re.fullmatch(r"[a-z0-9]", args.shortcut):
        sys.exit("shortcut: one lowercase letter or digit")
    if args.shortcut in TAKEN:
        sys.exit("shortcut '%s' is already used by %s" % (args.shortcut, TAKEN[args.shortcut]))
    if '"' in args.name or "\\" in args.name or len(args.name) > 24:
        sys.exit("name: at most 24 characters, no quotes or backslashes")

    target = os.path.join(ROOT, "extensions", args.id)
    if os.path.exists(target):
        sys.exit("extensions/%s already exists" % args.id)

    values = {"@ID@": args.id, "@NAME@": args.name, "@SHORTCUT@": args.shortcut,
              "@ORDER@": str(args.order)}
    os.makedirs(target)
    for source, destination in TEMPLATES.items():
        with open(os.path.join(ROOT, "template", source), encoding="utf-8") as handle:
            text = handle.read()
        for token, value in values.items():
            text = text.replace(token, value)
        with open(os.path.join(target, destination.format(id=args.id)), "w", encoding="utf-8") as out:
            out.write(text)
    print("Created extensions/%s/. Build the firmware (pio run) and it shows up in the carousel." % args.id)


if __name__ == "__main__":
    main()
