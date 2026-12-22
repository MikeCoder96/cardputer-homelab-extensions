"""PlatformIO build script of the homelab-extensions library.

Chooses which extensions are compiled and adds the build settings the vendored WireGuard
library needs. The firmware selects extensions in its platformio.ini:

    custom_homelab_extensions =
        proxmox
        nut

Leave the option out to build every extension in extensions/.
"""
import os

Import("env", "pio_lib_builder")  # noqa: F821 (provided by PlatformIO)

root = pio_lib_builder.path  # noqa: F821
extensions_dir = os.path.join(root, "extensions")

# Folders in extensions/ that are not extensions: shared headers.
SHARED = {"assets"}

available = sorted(
    name
    for name in os.listdir(extensions_dir)
    if os.path.isdir(os.path.join(extensions_dir, name)) and name not in SHARED
)

raw = env.GetProjectOption("custom_homelab_extensions", "")  # noqa: F821
requested = [item.strip() for item in raw.replace(",", "\n").splitlines() if item.strip()]

unknown = [name for name in requested if name not in available]
if unknown:
    env.Exit(  # noqa: F821
        "custom_homelab_extensions: unknown extension(s) %s. Available: %s"
        % (", ".join(unknown), ", ".join(available))
    )

selected = requested or available

# The framework (extensions/framework/, ui/, app/host.h, settings.h) and the local secrets.h live
# in the firmware's include/ directory, which PlatformIO does not add to libraries by itself.
env.Append(CPPPATH=[env.subst("$PROJECT_INCLUDE_DIR")])  # noqa: F821

# Everything is compiled by default; drop the folders that were not selected.
env.Replace(  # noqa: F821
    SRC_FILTER=["+<*>"] + ["-<%s%s>" % (name, os.sep) for name in available if name not in selected]
)

if "wireguard" in selected:
    # Settings of the vendored esp_wireguard; in ESP-IDF these come from its Kconfig.
    env.Append(  # noqa: F821
        CPPPATH=[os.path.join(extensions_dir, "wireguard", "esp_wireguard", "src")],
        CPPDEFINES=[
            ("CONFIG_WIREGUARD_ESP_NETIF", 1),
            ("CONFIG_WIREGUARD_MAX_PEERS", 1),
            ("CONFIG_WIREGUARD_MAX_SRC_IPS", 2),
            ("CONFIG_MAX_INITIATIONS_PER_SECOND", 2),
            ("CONFIG_WIREGUARD_x25519_IMPLEMENTATION_DEFAULT", 1),
        ],
    )

print("homelab-extensions: building %s" % ", ".join(selected))
