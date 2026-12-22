# Contributing

Thanks for adding to the Cardputer homelab extensions.

## Before opening a pull request

- Build the firmware with your change (`pio run` in the firmware repository, with this library as `symlink://../cardputer-homelab-extensions`). CI does the same on every push.
- Keep credentials out of the repository: no Wi-Fi passwords, API keys, tokens or service passwords, in code, examples, logs or screenshots. Add placeholders to `secrets.example.h` only.
- One extension per folder under `extensions/<id>/`, registered with `HOMELAB_REGISTER_EXTENSION` in its own `.cpp`. Do not add service-specific branches elsewhere.
- Every extension and every file app has a `README.md` next to it. Start from the one `tools/new_extension.py` generates.
- File apps live in `apps/<id>/<id>.json` without local addresses or credentials, and pass `python3 tools/validate_app.py`.
- Say which Cardputer model you tested on and what you tested. A compile alone is not a device test.

## Changing the extension contract

The contract (`ServiceExtension`, `ExtensionSettingField`, `ui::`, `host::`) belongs to the firmware repository. If a change there breaks existing extensions, the firmware bumps `HOMELAB_EXTENSION_API`, and this library moves to a matching release. Update the compatibility table in `README.md` with it.

## Pull requests

Include what changed and why, the build result, the device test result (or that hardware testing was not available), screenshots for display or navigation changes, and any configuration step users need. Keep them focused; do not mix formatting-only changes with behavior changes.
