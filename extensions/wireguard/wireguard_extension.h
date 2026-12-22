#pragma once

#include "extensions/framework/service_extension.h"

// WireGuard VPN. A background extension: no carousel entry, only settings fields (switch the
// VPN on or off, peer details) and a tunnel kept up on its own task. Everything the Cardputer
// sends goes through the tunnel while it is on, and stops if the tunnel is down (nothing leaks
// over the local Wi-Fi).
namespace wireguard_extension {

extern const ServiceExtension extension;

enum class State : uint8_t {
    Off,            // switched off in Settings
    NotConfigured,  // switched on, but a setting is missing or malformed
    WaitingForWifi,
    Connecting,     // clock, DNS and handshake
    Up,
    Error,          // the last attempt failed; it is retried
};

State state();
// Switched on in Settings, whatever the tunnel is doing.
bool enabled();
// Switched on, fully configured, and still on its way up: worth waiting for.
bool coming_up();

}  // namespace wireguard_extension
