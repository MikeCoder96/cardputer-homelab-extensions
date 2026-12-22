# esp_wireguard (vendored)

WireGuard for ESP-IDF/lwIP: <https://github.com/trombik/esp_wireguard> at commit `9217c5b`
(component version 0.9.0, BSD-3-Clause, see `LICENSE`). Built from sources, with one small change
(below), because PlatformIO's Arduino framework cannot take ESP-IDF components. The settings it
reads from Kconfig are defined as build flags in `platformio.ini`.

This library calls lwIP functions without the TCP/IP core lock, which the Arduino core's lwIP
(`CONFIG_LWIP_TCPIP_CORE_LOCKING`, `CONFIG_LWIP_CHECK_THREAD_SAFETY`) asserts on.
`../wireguard_extension.cpp` is the only caller: it uses `wireguardif.h` directly (the ESP-IDF
glue `esp_wireguard.c` is not included; its `esp_wireguard_connect()` deadlocked here) and takes
the lock around each step.

## Local changes

`src/wireguard-platform.c` takes its random bytes from `esp_fill_random()` instead of an mbedtls
entropy source plus CTR-DRBG. Arduino core 3.3+ ships mbedtls 4, where those APIs are private.
`src/wireguardif.c` finds the Wi-Fi interface with `netif_find(wireguardif_underlying_netif_name)`
instead of calling `esp_netif_get_netif_impl_name()`: that function takes the lwIP core lock, and
the caller already holds it (the lock is not recursive, so the tunnel setup deadlocked and froze
all networking). `wireguard_extension.cpp` looks the name up before it takes the lock.

Everything else is the upstream source.
