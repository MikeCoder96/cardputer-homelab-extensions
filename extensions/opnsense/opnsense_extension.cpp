#include "extensions/opnsense/opnsense_extension.h"
#include "extensions/framework/extension_registry.h"

#include "extensions/extension_config.h"
#include "extensions/assets/logo_assets.h"
#include "extensions/opnsense/opnsense_client.h"
#include "ui/ui.h"

namespace opnsense_extension {
namespace {

using ui::color::kBad;
using ui::color::kMuted;
using ui::color::kText;

constexpr uint16_t kAccent = ui::rgb(228, 74, 32);
constexpr size_t kVisibleInterfaces = 5;
constexpr int kInterfaceRowHeight = 18;
constexpr size_t kVisibleGateways = 3;
constexpr int kGatewayRowHeight = 30;

enum class View : uint8_t {
    Overview,
    Interfaces,
    Gateways,
};

opnsense::Client client;
opnsense::SystemStatus system_status;
opnsense::InterfaceStatus interfaces[24];
opnsense::GatewayStatus gateways[16];
opnsense::FirewallCounter counters[16];
size_t interface_count = 0;
size_t gateway_count = 0;
size_t counter_count = 0;
size_t selected_interface = 0;
size_t selected_gateway = 0;
View view = View::Overview;
bool checked = false;
bool online = false;
String error;

bool is_up(const String& status) {
    String normalized = status;
    normalized.toLowerCase();
    return normalized == "online" || normalized == "up";
}

String first_token(const String& value) {
    const int separator = value.indexOf(',');
    String token = separator < 0 ? value : value.substring(0, separator);
    token.trim();
    return token.isEmpty() ? String("-") : token;
}

// OPNsense reports uptime as "N days, HH:MM:SS" or "HH:MM:SS".
String compact_uptime(const String& raw) {
    String clock = raw;
    uint64_t days = 0;
    if (raw.indexOf("day") >= 0) {
        days = static_cast<uint64_t>(raw.toInt());
        const int comma = raw.indexOf(',');
        clock = comma >= 0 ? raw.substring(comma + 1) : String();
        clock.trim();
    }
    const int colon = clock.indexOf(':');
    if (colon < 0 && days == 0) {
        return raw.isEmpty() ? String("-") : raw;
    }
    const uint64_t hours = static_cast<uint64_t>(clock.toInt());
    const uint64_t minutes =
        colon >= 0 ? static_cast<uint64_t>(clock.substring(colon + 1).toInt()) : 0;
    return ui::duration(days * 86400ULL + hours * 3600ULL + minutes * 60ULL);
}

void refresh_data() {
    online = client.refresh(
        system_status,
        interfaces, sizeof(interfaces) / sizeof(interfaces[0]), interface_count,
        gateways, sizeof(gateways) / sizeof(gateways[0]), gateway_count,
        counters, sizeof(counters) / sizeof(counters[0]), counter_count);
    checked = true;
    error = online ? "" : client.last_error();
    if (selected_interface >= interface_count) {
        selected_interface = interface_count == 0 ? 0 : interface_count - 1;
    }
    if (selected_gateway >= gateway_count) {
        selected_gateway = gateway_count == 0 ? 0 : gateway_count - 1;
    }
}

void reload() {
    ui::loading("OPNSENSE", kAccent, "Loading firewall status...");
    refresh_data();
}

bool draw_error() {
    if (error.isEmpty()) {
        return false;
    }
    ui::header_pill("ERROR", kBad);
    ui::message("Request failed", error, kBad);
    static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
    ui::footer(hints);
    return true;
}

void draw_stat(int x, int width, const char* label, const String& value) {
    ui::text(label, x, 36, ui::font_small(), kMuted);
    ui::text(ui::fit(value, width, ui::font_body()), x, 49, ui::font_body(), kText);
}

void draw_overview() {
    ui::header("OPNSENSE", kAccent);
    if (draw_error()) {
        return;
    }
    ui::header_pill("ONLINE", ui::color::kGood);

    ui::card(ui::kMargin, 29, ui::kWidth - ui::kMargin * 2, 29);
    draw_stat(16, 68, "UPTIME", compact_uptime(system_status.uptime));
    draw_stat(90, 66, "LOAD", first_token(system_status.load_average));
    ui::text("CPU TEMP", 164, 36, ui::font_small(), kMuted);
    const String& temperature = system_status.cpu_temperature;
    if (temperature.isEmpty() || temperature == "-") {
        ui::text("-", 164, 49, ui::font_body(), kText);
    } else {
        ui::temperature(temperature, 164, 49, ui::font_body(),
                        ui::temperature_color(temperature.toFloat(), 70.0f, 85.0f));
    }

    const float memory = ui::ratio(system_status.memory_used, system_status.memory_total);
    ui::metric(67, "MEM", memory,
               ui::bytes(system_status.memory_used) + " / " +
                   ui::bytes(system_status.memory_total),
               ui::level_color(memory));

    size_t interfaces_up = 0;
    for (size_t index = 0; index < interface_count; ++index) {
        interfaces_up += is_up(interfaces[index].status) ? 1 : 0;
    }
    size_t gateways_up = 0;
    for (size_t index = 0; index < gateway_count; ++index) {
        gateways_up += is_up(gateways[index].status) ? 1 : 0;
    }
    uint64_t firewall_total = 0;
    for (size_t index = 0; index < counter_count; ++index) {
        firewall_total += counters[index].value;
    }
    ui::tile(ui::kMargin, 79, 72, 37, "INTERFACES",
             String(interfaces_up) + " / " + String(interface_count), ui::color::kInfo);
    ui::tile(84, 79, 72, 37, "GATEWAYS",
             String(gateways_up) + " / " + String(gateway_count),
             gateways_up == gateway_count ? ui::color::kGood : ui::color::kWarn);
    ui::tile(160, 79, 72, 37, "FW EVENTS", ui::count(firewall_total), kAccent);

    static const ui::Hint hints[] = {
        {"I", "Ifaces"}, {"G", "Gateways"}, {"R", "Refresh"}, {"ESC", "Home"}};
    ui::footer(hints);
}

void draw_interfaces() {
    ui::header("INTERFACES", kAccent);
    if (draw_error()) {
        return;
    }
    ui::header_counter(selected_interface, interface_count);
    const size_t first =
        ui::window_start(selected_interface, kVisibleInterfaces, interface_count);
    const size_t last = min(interface_count, first + kVisibleInterfaces);
    for (size_t index = first; index < last; ++index) {
        const opnsense::InterfaceStatus& item = interfaces[index];
        const int y = ui::kContentTop + static_cast<int>(index - first) * kInterfaceRowHeight;
        const int cy = y + kInterfaceRowHeight / 2;
        if (index == selected_interface) {
            ui::row_highlight(y, kInterfaceRowHeight, kAccent);
        }
        ui::gfx().fillCircle(15, cy, 3, ui::state_color(item.status));
        const String& name = item.description.isEmpty() ? item.identifier : item.description;
        ui::text(ui::fit(name, 70, ui::font_body()), 24, cy, ui::font_body(), kText);
        ui::text(ui::fit(item.device, 34, ui::font_small()), 100, cy,
                 ui::font_small(), kMuted);
        ui::text(ui::fit(item.address, 90, ui::font_small()), 228, cy,
                 ui::font_small(), kText, ui::Datum::middle_right);
    }
    ui::scrollbar(ui::kContentTop, kInterfaceRowHeight * kVisibleInterfaces, first,
                  kVisibleInterfaces, interface_count);
    static const ui::Hint hints[] = {
        {ui::kKeyUpDown, "Scroll"}, {"R", "Refresh"}, {ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

void draw_gateways() {
    ui::header("GATEWAYS", kAccent);
    if (draw_error()) {
        return;
    }
    ui::header_counter(selected_gateway, gateway_count);
    const size_t first = ui::window_start(selected_gateway, kVisibleGateways, gateway_count);
    const size_t last = min(gateway_count, first + kVisibleGateways);
    for (size_t index = first; index < last; ++index) {
        const opnsense::GatewayStatus& item = gateways[index];
        const int y = ui::kContentTop + static_cast<int>(index - first) * kGatewayRowHeight;
        if (index == selected_gateway) {
            ui::row_highlight(y, kGatewayRowHeight - 2, kAccent);
        }
        const uint16_t state = ui::state_color(item.status);
        ui::gfx().fillCircle(15, y + 9, 3, state);
        ui::text(ui::fit(item.name, 130, ui::font_body()), 24, y + 9,
                 ui::font_body(), kText);
        ui::text(item.delay.isEmpty() ? String("-") : item.delay, 228, y + 9,
                 ui::font_small(), state, ui::Datum::middle_right);
        ui::text(ui::fit(item.interface_name + "  loss " + item.loss, 150, ui::font_small()),
                 24, y + 21, ui::font_small(), kMuted);
        if (item.default_gateway) {
            ui::text("DEFAULT", 228, y + 21, ui::font_small(), ui::color::kInfo,
                     ui::Datum::middle_right);
        }
    }
    ui::scrollbar(ui::kContentTop, kGatewayRowHeight * kVisibleGateways, first,
                  kVisibleGateways, gateway_count);
    static const ui::Hint hints[] = {
        {ui::kKeyUpDown, "Scroll"}, {"R", "Refresh"}, {ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

size_t step(size_t value, size_t count, char key) {
    if (key == ext_key::kUp && value > 0) {
        return value - 1;
    }
    if (key == ext_key::kDown && value + 1 < count) {
        return value + 1;
    }
    return value;
}

ServiceStatus status() {
    return network_service_status(checked, online);
}

void draw_logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    ui::bitmap(gfx, x, y, kServiceLogoSize, kServiceLogoSize, kOpnsenseLogo);
}

void initialize() {
    refresh_data();
}

void open() {
    view = View::Overview;
    selected_interface = 0;
    selected_gateway = 0;
    if (!online) {
        reload();
    }
}

void draw() {
    ui::clear();
    switch (view) {
        case View::Overview:
            draw_overview();
            break;
        case View::Interfaces:
            draw_interfaces();
            break;
        case View::Gateways:
            draw_gateways();
            break;
    }
    ui::present();
}

bool handle_key(char key) {
    if (key == 'r') {
        reload();
        return true;
    }
    switch (view) {
        case View::Overview:
            if (key == 'i') {
                view = View::Interfaces;
                return true;
            }
            if (key == 'g') {
                view = View::Gateways;
                return true;
            }
            return false;
        case View::Interfaces:
            if (key == ext_key::kLeft) {
                view = View::Overview;
                return true;
            }
            selected_interface = step(selected_interface, interface_count, key);
            return key == ext_key::kUp || key == ext_key::kDown;
        case View::Gateways:
            if (key == ext_key::kLeft) {
                view = View::Overview;
                return true;
            }
            selected_gateway = step(selected_gateway, gateway_count, key);
            return key == ext_key::kUp || key == ext_key::kDown;
    }
    return false;
}

void read_host(String& value) {
    value = String(extension_config::opnsense_host) + ":" + String(extension_config::opnsense_port);
}

void read_auth_source(String& value) {
    value = "include/secrets.h";
}

void write_read_only(const String&) {
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    if (capacity < 2) {
        return 0;
    }
    fields[0] = {"OPNSENSE", "Host", false, true, read_host, write_read_only};
    fields[1] = {"OPNSENSE", "API key", false, true, read_auth_source, write_read_only};
    return 2;
}

}  // namespace

const ServiceExtension extension = {
    "OPNSENSE",
    'o',
    kAccent,
    status,
    draw_logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
};

HOMELAB_REGISTER_EXTENSION(extension, 20)

}  // namespace opnsense_extension
