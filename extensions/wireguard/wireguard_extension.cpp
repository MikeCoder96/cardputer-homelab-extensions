#include "extensions/wireguard/wireguard_extension.h"

#include <Preferences.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/tcpip.h>
#include <mbedtls/base64.h>
#include <time.h>

#include <mutex>

#include "extensions/extension_config.h"
#include "extensions/framework/extension_registry.h"
#include "ui/ui.h"

#include <esp_netif.h>

extern "C" {
#include <lwip/ip.h>
#include <lwip/ip_addr.h>
#include <lwip/netif.h>
#include <wireguardif.h>
}


namespace wireguard_extension {
namespace {

constexpr const char* kNamespace = "wireguard";
constexpr unsigned long kClockTimeoutMs = 15000;
// No handshake for this long, or a tunnel that stays down for it: start over (DNS is asked again,
// so a dynamic-DNS endpoint that moved is found).
constexpr unsigned long kHandshakeTimeoutMs = 30000;
constexpr unsigned long kRetryDelayMs = 10000;
constexpr time_t kMinValidTime = 1700000000;  // the clock counts as set once it is past 2023
constexpr uint32_t kTaskStackBytes = 10 * 1024;
constexpr size_t kKeyLength = 44;  // base64 of 32 bytes
constexpr const char* kInterrupted = "Interrupted";

// ---------------------------------------------------------------- settings

struct Config {
    bool enabled = false;
    String ip;  // this device's address inside the tunnel
    String host;
    uint16_t port = 0;
    String public_key;
    String private_key;
    String preshared_key;  // optional
    uint16_t keepalive = 0;
};

std::mutex mutex;
Config config;
bool config_loaded = false;
uint32_t config_version = 1;

void load_locked() {
    if (config_loaded) {
        return;
    }
    config_loaded = true;
    // Until something is saved in Settings, the profile compiled in from secrets.h is used. It
    // never switches the VPN on by itself.
    config.ip = extension_config::wireguard_local_ip;
    config.host = extension_config::wireguard_endpoint;
    config.port = extension_config::wireguard_port;
    config.public_key = extension_config::wireguard_server_public_key;
    config.private_key = extension_config::wireguard_private_key;
    config.preshared_key = extension_config::wireguard_preshared_key;
    config.keepalive = extension_config::wireguard_keepalive;
    Preferences preferences;
    if (!preferences.begin(kNamespace, true)) {
        return;  // nothing saved yet
    }
    config.enabled = preferences.getUChar("on", 0) != 0;
    config.ip = preferences.getString("ip", config.ip);
    config.host = preferences.getString("host", config.host);
    config.port = preferences.getUShort("port", config.port);
    config.public_key = preferences.getString("pub", config.public_key);
    config.private_key = preferences.getString("priv", config.private_key);
    config.preshared_key = preferences.getString("psk", config.preshared_key);
    config.keepalive = preferences.getUShort("ka", config.keepalive);
    preferences.end();
}

Config snapshot(uint32_t* version = nullptr) {
    std::lock_guard<std::mutex> lock(mutex);
    load_locked();
    if (version != nullptr) {
        *version = config_version;
    }
    return config;
}

// Applies `change` to the stored settings and wakes the tunnel task.
template <typename Change>
void update(Change change) {
    std::lock_guard<std::mutex> lock(mutex);
    load_locked();
    change(config);
    ++config_version;
    Preferences preferences;
    if (!preferences.begin(kNamespace, false)) {
        return;
    }
    preferences.putUChar("on", config.enabled ? 1 : 0);
    preferences.putString("ip", config.ip);
    preferences.putString("host", config.host);
    preferences.putUShort("port", config.port);
    preferences.putString("pub", config.public_key);
    preferences.putString("priv", config.private_key);
    preferences.putString("psk", config.preshared_key);
    preferences.putUShort("ka", config.keepalive);
    preferences.end();
}

String trimmed(const String& value) {
    String copy = value;
    copy.trim();
    return copy;
}

bool valid_key(const String& key) {
    unsigned char decoded[40];
    size_t length = 0;
    return key.length() == kKeyLength &&
           mbedtls_base64_decode(decoded, sizeof(decoded), &length,
                                 reinterpret_cast<const unsigned char*>(key.c_str()),
                                 key.length()) == 0 &&
           length == 32;
}

// Why the settings cannot start a tunnel yet, or nullptr when they can. Short, for the Settings list.
const char* problem_with(const Config& value) {
    IPAddress address;
    if (!address.fromString(value.ip) || address == IPAddress(0, 0, 0, 0)) {
        return "Local IP not set";
    }
    if (value.host.isEmpty()) {
        return "Endpoint not set";
    }
    if (value.port == 0) {
        return "Port not set";
    }
    if (!valid_key(value.public_key)) {
        return "Server key invalid";
    }
    if (!valid_key(value.private_key)) {
        return "Private key invalid";
    }
    if (!value.preshared_key.isEmpty() && !valid_key(value.preshared_key)) {
        return "Preshared key invalid";
    }
    return nullptr;
}

// ----------------------------------------------------------- published state

State current_state = State::Off;
char status_text[40] = "Off";

void publish(State next, const char* text) {
    bool changed;
    {
        std::lock_guard<std::mutex> lock(mutex);
        changed = next != current_state || strcmp(text, status_text) != 0;
        current_state = next;
        strlcpy(status_text, text, sizeof(status_text));
    }
    if (changed) {
        Serial.printf("[wireguard] %s\n", text);
    }
}

// ------------------------------------------------------------------- tunnel
//
// lwIP in this firmware runs with core locking and thread checks on, so every lwIP call below
// (the WireGuard library sits on lwIP directly) holds the TCP/IP core lock. It is taken per step
// and never across a call that takes it again (a DNS lookup, or esp_netif's own lookups: the
// lock is not recursive). The endpoint is resolved first, outside the lock.

struct Session {
    bool active = false;
    struct netif wg_netif = {};
    struct netif* netif = nullptr;
    struct netif* previous_default = nullptr;
    uint8_t peer_index = WIREGUARDIF_INVALID_INDEX;
    struct wireguardif_peer peer = {};
    uint8_t preshared[32];
    char private_key[kKeyLength + 1];
    char public_key[kKeyLength + 1];
};

Session session;

bool peer_up() {
    ip_addr_t endpoint;
    u16_t port;
    LOCK_TCPIP_CORE();
    const bool up = wireguardif_peer_is_up(session.netif, session.peer_index, &endpoint, &port) == ERR_OK;
    UNLOCK_TCPIP_CORE();
    return up;
}

void stop_tunnel() {
    if (!session.active) {
        return;
    }
    LOCK_TCPIP_CORE();
    // Clearing the address first lets clients using the tunnel see it go before the peer does.
    netif_set_ipaddr(session.netif, IP4_ADDR_ANY4);
    wireguardif_disconnect(session.netif, session.peer_index);
    wireguardif_remove_peer(session.netif, session.peer_index);
    wireguardif_shutdown(session.netif);
    netif_remove(session.netif);
    wireguardif_fini(session.netif);
    netif_set_default(session.previous_default);
    UNLOCK_TCPIP_CORE();
    session.netif = nullptr;
    session.peer_index = WIREGUARDIF_INVALID_INDEX;
    session.active = false;
}

bool clock_is_set() {
    return time(nullptr) >= kMinValidTime;
}

// Returns nullptr once the tunnel is starting, else why it could not. `permanent` is set when the
// attempt left lwIP in a state it cannot retry from (only a settings change helps).
const char* start_tunnel(const Config& value, uint32_t version, bool& permanent) {
    if (!clock_is_set()) {
        // The handshake carries a timestamp, so the clock has to be right first.
        publish(State::Connecting, "Setting the clock");
        configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
        const unsigned long started = millis();
        while (!clock_is_set() && millis() - started < kClockTimeoutMs) {
            uint32_t now_version;
            snapshot(&now_version);
            if (WiFi.status() != WL_CONNECTED || now_version != version) {
                return kInterrupted;
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        if (!clock_is_set()) {
            return "Clock not set";
        }
    }

    publish(State::Connecting, "Finding the endpoint");
    IPAddress endpoint;
    if (!WiFi.hostByName(value.host.c_str(), endpoint)) {
        return "Endpoint not found";
    }
    IPAddress address;
    address.fromString(value.ip);

    // The tunnel's UDP traffic leaves through the Wi-Fi interface. Its lwIP name is looked up here
    // because the lookup takes the core lock.
    esp_netif_t* wifi = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (wifi == nullptr ||
        esp_netif_get_netif_impl_name(wifi, wireguardif_underlying_netif_name) != ESP_OK) {
        return "Wi-Fi interface not found";
    }

    strlcpy(session.private_key, value.private_key.c_str(), sizeof(session.private_key));
    strlcpy(session.public_key, value.public_key.c_str(), sizeof(session.public_key));

    wireguardif_peer_init(&session.peer);
    session.peer.public_key = session.public_key;
    session.peer.preshared_key = nullptr;
    if (!value.preshared_key.isEmpty()) {
        size_t length = 0;
        mbedtls_base64_decode(session.preshared, sizeof(session.preshared), &length,
                              reinterpret_cast<const unsigned char*>(value.preshared_key.c_str()),
                              value.preshared_key.length());
        session.peer.preshared_key = session.preshared;
    }
    session.peer.keep_alive = value.keepalive;
    // Everything goes through the tunnel (0.0.0.0/0).
    session.peer.endpoint_ip = IPADDR4_INIT(static_cast<uint32_t>(endpoint));
    session.peer.endport_port = value.port;

    ip_addr_t local = IPADDR4_INIT(static_cast<uint32_t>(address));
    ip_addr_t netmask = IPADDR4_INIT(0xFFFFFFFFu);
    ip_addr_t gateway = IPADDR4_INIT(0);
    struct wireguardif_init_data init = {};
    init.private_key = session.private_key;
    init.listen_port = 0;
    init.bind_netif = nullptr;

    publish(State::Connecting, "Waiting for handshake");
    LOCK_TCPIP_CORE();
    session.netif = netif_add(&session.wg_netif, ip_2_ip4(&local), ip_2_ip4(&netmask), ip_2_ip4(&gateway),
                              &init, &wireguardif_init, &ip_input);
    if (session.netif != nullptr) {
        netif_set_up(session.netif);  // the link comes up by itself when the peer answers
    }
    UNLOCK_TCPIP_CORE();
    if (session.netif == nullptr) {
        permanent = true;
        return "Tunnel setup failed";
    }

    LOCK_TCPIP_CORE();
    const err_t added = wireguardif_add_peer(session.netif, &session.peer, &session.peer_index);
    UNLOCK_TCPIP_CORE();
    bool failed = added != ERR_OK || session.peer_index == WIREGUARDIF_INVALID_INDEX;

    if (!failed) {
        LOCK_TCPIP_CORE();
        failed = wireguardif_connect(session.netif, session.peer_index) != ERR_OK;
        if (!failed) {
            // From here on everything is sent through the tunnel, or dropped while it is down.
            session.previous_default = netif_default;
            netif_set_default(session.netif);
        }
        UNLOCK_TCPIP_CORE();
    }
    session.active = true;  // so that stop_tunnel() removes what was built, even on failure
    if (failed) {
        stop_tunnel();
        return "Tunnel setup failed";
    }
    return nullptr;
}

void tunnel_task(void*) {
    unsigned long started_at = 0;     // when the running tunnel was started
    unsigned long down_since = 0;     // 0 while the peer is up
    unsigned long retry_after = 0;    // no new attempt before this
    uint32_t running_version = 0;
    uint32_t blocked_version = 0;     // settings version that left the library unusable

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        uint32_t version = 0;
        const Config value = snapshot(&version);
        const char* problem = value.enabled ? problem_with(value) : nullptr;
        const bool wifi = WiFi.status() == WL_CONNECTED;
        const bool wanted = value.enabled && problem == nullptr;
        const unsigned long now = millis();

        if (session.active &&
            (!wanted || !wifi || version != running_version ||
             (down_since != 0 && now - down_since > kHandshakeTimeoutMs))) {
            stop_tunnel();
            retry_after = now + (wanted && wifi && version == running_version ? kRetryDelayMs : 0);
        }

        if (!value.enabled) {
            publish(State::Off, "Off");
            continue;
        }
        if (problem != nullptr) {
            publish(State::NotConfigured, problem);
            continue;
        }
        if (!wifi) {
            publish(State::WaitingForWifi, "Waiting for Wi-Fi");
            continue;
        }
        if (blocked_version == version) {
            continue;  // keeps the error already shown
        }

        if (!session.active) {
            if (now < retry_after) {
                continue;
            }
            bool permanent = false;
            const char* failure = start_tunnel(value, version, permanent);
            if (failure != nullptr) {
                if (strcmp(failure, kInterrupted) == 0) {
                    continue;  // Wi-Fi dropped or a setting changed: the next pass shows the state
                }
                publish(State::Error, failure);
                retry_after = millis() + kRetryDelayMs;
                if (permanent) {
                    blocked_version = version;
                }
                continue;
            }
            running_version = version;
            started_at = millis();
            down_since = started_at;
        }

        if (peer_up()) {
            down_since = 0;
            publish(State::Up, "Connected");
        } else {
            if (down_since == 0) {
                down_since = now;
            }
            publish(State::Connecting, now - started_at > 5000 ? "No handshake yet" : "Waiting for handshake");
        }
    }
}

void initialize() {
    static bool started = false;
    if (started) {
        return;
    }
    started = true;
    xTaskCreatePinnedToCore(tunnel_task, "wireguard", kTaskStackBytes, nullptr, 1, nullptr, 0);
}

// ---------------------------------------------------------- settings fields

const char* const kOnOff[] = {"Off", "On"};

void read_enabled(String& value) {
    value = snapshot().enabled ? "1" : "0";
}
void write_enabled(const String& value) {
    update([&](Config& c) { c.enabled = value.toInt() != 0; });
}

void read_status(String& value) {
    std::lock_guard<std::mutex> lock(mutex);
    value = status_text;
}

void read_ip(String& value) {
    value = snapshot().ip;
}
void write_ip(const String& value) {
    update([&](Config& c) { c.ip = trimmed(value); });
}

void read_host(String& value) {
    value = snapshot().host;
}
void write_host(const String& value) {
    update([&](Config& c) { c.host = trimmed(value); });
}

void read_port(String& value) {
    value = String(snapshot().port);
}
void write_port(const String& value) {
    update([&](Config& c) { c.port = static_cast<uint16_t>(constrain(value.toInt(), 1, 65535)); });
}

void read_public_key(String& value) {
    value = snapshot().public_key;
}
void write_public_key(const String& value) {
    update([&](Config& c) { c.public_key = trimmed(value); });
}

void read_private_key(String& value) {
    value = snapshot().private_key;
}
void write_private_key(const String& value) {
    update([&](Config& c) { c.private_key = trimmed(value); });
}

void read_preshared_key(String& value) {
    value = snapshot().preshared_key;
}
void write_preshared_key(const String& value) {
    update([&](Config& c) { c.preshared_key = trimmed(value); });
}

void read_keepalive(String& value) {
    value = String(snapshot().keepalive);
}
void write_keepalive(const String& value) {
    update([&](Config& c) { c.keepalive = static_cast<uint16_t>(constrain(value.toInt(), 0, 120)); });
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    constexpr size_t kCount = 9;
    if (capacity < kCount) {
        return 0;
    }
    constexpr const char* kCategory = "WIREGUARD";
    fields[0] = {kCategory, "VPN", false, false, read_enabled, write_enabled,
                 0, 0, 0, nullptr, false, kOnOff, 2};
    fields[1] = {kCategory, "Status", false, true, read_status, nullptr};
    fields[2] = {kCategory, "Local IP", false, false, read_ip, write_ip};
    fields[3] = {kCategory, "Endpoint", false, false, read_host, write_host};
    fields[4] = {kCategory, "Port", false, false, read_port, write_port};
    fields[5] = {kCategory, "Server key", false, false, read_public_key, write_public_key};
    fields[6] = {kCategory, "Private key", true, false, read_private_key, write_private_key,
                 0, 0, 0, nullptr, true};
    fields[7] = {kCategory, "Preshared key", true, false, read_preshared_key, write_preshared_key,
                 0, 0, 0, nullptr, true};
    fields[8] = {kCategory, "Keepalive", false, false, read_keepalive, write_keepalive,
                 0, 120, 5, " s"};
    return kCount;
}

}  // namespace

State state() {
    std::lock_guard<std::mutex> lock(mutex);
    return current_state;
}

bool enabled() {
    return snapshot().enabled;
}

bool coming_up() {
    const State now = state();
    return enabled() && (now == State::Connecting || now == State::WaitingForWifi);
}

// A shield next to the HOMELAB title while the VPN is switched on: green once the tunnel is up,
// amber while it is coming up or waiting for Wi-Fi, red when it cannot start. Nothing when off.
int32_t draw_header_badge(lgfx::LovyanGFX& gfx, int32_t x, int32_t baseline) {
    if (!enabled()) {
        return 0;
    }
    uint16_t color = ui::color::kBad;
    switch (state()) {
        case State::Up:
            color = ui::color::kGood;
            break;
        case State::Connecting:
        case State::WaitingForWifi:
            color = ui::color::kWarn;
            break;
        default:
            break;
    }
    const int32_t top = baseline - 11;
    gfx.fillRoundRect(x, top, 12, 8, 2, color);
    gfx.fillTriangle(x, top + 6, x + 11, top + 6, x + 5, top + 14, color);
    gfx.drawLine(x + 3, top + 5, x + 5, top + 8, ui::color::kBackground);  // a check mark
    gfx.drawLine(x + 5, top + 8, x + 9, top + 3, ui::color::kBackground);
    return 12;
}

// With the VPN on, services are only reached through the tunnel, so the first checks wait for it.
const char* boot_wait() {
    return coming_up() ? "Connecting the VPN..." : nullptr;
}

// No screens: the shell only reads the settings fields, draws the badge and calls initialize() at
// boot.
const ServiceExtension extension = {
    "WIREGUARD", 0, ui::rgb(136, 21, 22), nullptr, nullptr, initialize, nullptr, nullptr, nullptr,
    settings_provider, nullptr, nullptr, draw_header_badge, boot_wait,
};

HOMELAB_REGISTER_BACKGROUND_EXTENSION(extension)

}  // namespace wireguard_extension
