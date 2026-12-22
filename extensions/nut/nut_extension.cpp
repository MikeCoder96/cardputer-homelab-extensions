#include <Preferences.h>
#include <WiFi.h>

#include "extensions/extension_config.h"
#include "extensions/nut/nut_extension.h"
#include "extensions/framework/extension_registry.h"
#include "ui/ui.h"

// Optional compile-time defaults; values saved in Settings take precedence.
#ifndef HOMELAB_NUT_HOST
#define HOMELAB_NUT_HOST ""
#endif
#ifndef HOMELAB_NUT_PORT
#define HOMELAB_NUT_PORT 3493
#endif
#ifndef HOMELAB_NUT_UPS
#define HOMELAB_NUT_UPS ""
#endif

namespace nut_extension {
namespace {

using ui::color::kMuted;
using ui::color::kText;

constexpr unsigned long kNutTimeoutMs = 3000;
constexpr uint16_t kAccent = ui::rgb(46, 204, 160);
constexpr int kColumnX = 100;
constexpr int kColumnWidth = ui::kWidth - ui::kMargin - kColumnX;

String nut_host;
uint16_t nut_port = HOMELAB_NUT_PORT;
String nut_name;
// Model text from LIST UPS, for example "VulTech UPS1050VA".
String nut_description;
String nut_status_value;
String nut_battery_charge;
String nut_load;
String nut_runtime;
String nut_input_voltage;
String nut_realpower;
String nut_realpower_nominal;
String nut_temperature;
String nut_error;
bool nut_checked = false;
bool nut_online = false;

void load_configuration() {
    nut_host = HOMELAB_NUT_HOST;
    nut_port = HOMELAB_NUT_PORT;
    String name = HOMELAB_NUT_UPS;
    Preferences preferences;
    if (preferences.begin("nut", true)) {
        nut_host = preferences.getString("host", nut_host);
        nut_port = preferences.getUShort("port", nut_port);
        name = preferences.getString("name", name);
        preferences.end();
    }
    // Keep a name discovered with LIST UPS when none is configured.
    if (!name.isEmpty() || nut_name.isEmpty()) {
        nut_name = name;
    }
}

void write_string(const char* key, const String& value) {
    Preferences preferences;
    if (!preferences.begin("nut", false)) {
        return;
    }
    preferences.putString(key, value);
    preferences.end();
}

void read_host(String& value) {
    load_configuration();
    value = nut_host;
}

void write_host(const String& value) {
    nut_host = value;
    write_string("host", value);
}

void read_port(String& value) {
    load_configuration();
    value = String(nut_port);
}

void write_port(const String& value) {
    nut_port = static_cast<uint16_t>(constrain(value.toInt(), 1, 65535));
    Preferences preferences;
    if (preferences.begin("nut", false)) {
        preferences.putUShort("port", nut_port);
        preferences.end();
    }
}

void read_ups_name(String& value) {
    load_configuration();
    value = nut_name;
}

void write_ups_name(const String& value) {
    nut_name = value;
    nut_description = "";
    write_string("name", value);
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    if (capacity < 3) {
        return 0;
    }
    fields[0] = {"NUT UPS", "Host", false, false, read_host, write_host};
    fields[1] = {"NUT UPS", "Port", false, false, read_port, write_port};
    fields[2] = {"NUT UPS", "UPS name", false, false, read_ups_name, write_ups_name};
    return 3;
}

bool read_line(WiFiClient& client, String& line) {
    const unsigned long started = millis();
    while (millis() - started < kNutTimeoutMs) {
        if (client.available()) {
            line = client.readStringUntil('\n');
            line.trim();
            return true;
        }
        delay(5);
    }
    return false;
}

// Sends one LIST command and passes every reply line up to "END ..." to handle_line.
// Lines are handled as they arrive, so long variable lists need no buffer.
bool query(WiFiClient& client, const String& command, void (*handle_line)(const String&)) {
    client.print(command);
    client.print('\n');
    String line;
    while (read_line(client, line)) {
        if (line.startsWith("END ")) {
            return true;
        }
        if (line.startsWith("ERR ")) {
            nut_error = "NUT " + line;
            return false;
        }
        handle_line(line);
    }
    nut_error = "NUT response timeout";
    return false;
}

// Reads the value between the first and last quote of a reply line.
String quoted_value(const String& line, int from) {
    const int start = line.indexOf('"', from) + 1;
    const int end = line.lastIndexOf('"');
    return start > 0 && end >= start ? line.substring(start, end) : String();
}

// UPS <name> "<description>"
void handle_ups(const String& line) {
    if (!line.startsWith("UPS ")) {
        return;
    }
    const int end = line.indexOf(' ', 4);
    if (end <= 4) {
        return;
    }
    const String name = line.substring(4, end);
    if (nut_name.isEmpty()) {
        nut_name = name;
    }
    if (name == nut_name) {
        nut_description = quoted_value(line, end);
    }
}

// VAR <ups> <key> "<value>"
void handle_variable(const String& line) {
    if (!line.startsWith("VAR ")) {
        return;
    }
    const int key_start = line.indexOf(' ', 4) + 1;
    const int key_end = line.indexOf(' ', key_start);
    if (key_start <= 0 || key_end <= key_start) {
        return;
    }
    const String key = line.substring(key_start, key_end);
    const String value = quoted_value(line, key_end);
    if (key == "ups.status") {
        nut_status_value = value;
    } else if (key == "battery.charge") {
        nut_battery_charge = value;
    } else if (key == "ups.load") {
        nut_load = value;
    } else if (key == "battery.runtime") {
        nut_runtime = value;
    } else if (key == "input.voltage") {
        nut_input_voltage = value;
    } else if (key == "ups.realpower") {
        nut_realpower = value;
    } else if (key == "ups.realpower.nominal") {
        nut_realpower_nominal = value;
    } else if (key == "ups.temperature") {
        nut_temperature = value;
    }
}

bool refresh() {
    load_configuration();
    nut_checked = true;
    nut_online = false;
    nut_error = "";
    nut_status_value = "";
    nut_battery_charge = "";
    nut_load = "";
    nut_runtime = "";
    nut_input_voltage = "";
    nut_realpower = "";
    nut_realpower_nominal = "";
    nut_temperature = "";
    if (WiFi.status() != WL_CONNECTED) {
        nut_error = "WiFi disconnected";
        return false;
    }
    if (nut_host.isEmpty()) {
        nut_error = "Set the NUT host in Settings.";
        return false;
    }
    WiFiClient client;
    if (!client.connect(nut_host.c_str(), nut_port, kNutTimeoutMs)) {
        nut_error = "Cannot reach " + nut_host + ":" + String(nut_port);
        return false;
    }
    // One connection serves both commands. LIST UPS runs until the name and
    // description are known, then only LIST VAR is needed.
    bool ok = true;
    if (nut_name.isEmpty() || nut_description.isEmpty()) {
        ok = query(client, "LIST UPS", handle_ups);
        if (ok && nut_name.isEmpty()) {
            nut_error = "No UPS found";
            ok = false;
        }
    }
    ok = ok && query(client, "LIST VAR " + nut_name, handle_variable);
    client.print("LOGOUT\n");
    client.stop();
    nut_online = ok;
    return ok;
}

void reload() {
    ui::loading("NUT UPS", kAccent, "Querying UPS...");
    refresh();
}

float percentage(const String& value) {
    return constrain(value.toFloat(), 0.0f, 100.0f) / 100.0f;
}

// Real power, or load x nominal power when the UPS does not report watts.
String power_text() {
    if (!nut_realpower.isEmpty()) {
        return String(lroundf(nut_realpower.toFloat())) + " W";
    }
    if (!nut_load.isEmpty() && !nut_realpower_nominal.isEmpty()) {
        return String(lroundf(nut_load.toFloat() * nut_realpower_nominal.toFloat() / 100.0f)) +
               " W";
    }
    return "-";
}

// Maps the NUT ups.status flags to a label and color.
const char* power_state(uint16_t& color) {
    if (nut_status_value.indexOf("LB") >= 0) {
        color = ui::color::kBad;
        return "LOW BATTERY";
    }
    if (nut_status_value.indexOf("OB") >= 0) {
        color = ui::color::kWarn;
        return "ON BATTERY";
    }
    if (nut_status_value.indexOf("OL") >= 0) {
        color = ui::color::kGood;
        return "ON LINE";
    }
    color = ui::color::kWarn;
    return nut_status_value.isEmpty() ? "UNKNOWN" : nut_status_value.c_str();
}

void draw_pair(int y, const char* label, const String& value) {
    ui::text(label, kColumnX, y, ui::font_small(), kMuted);
    ui::text(value, ui::kWidth - ui::kMargin, y, ui::font_body(), kText,
             ui::Datum::middle_right);
}

void draw() {
    ui::clear();
    ui::header("NUT UPS", kAccent);
    if (!nut_error.isEmpty()) {
        ui::header_pill("ERROR", ui::color::kBad);
        ui::message("UPS unavailable", nut_error, ui::color::kBad);
        static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
        ui::footer(hints);
        ui::present();
        return;
    }

    uint16_t state_color = ui::color::kWarn;
    const char* state = power_state(state_color);
    ui::header_pill(state, state_color);

    const float battery = percentage(nut_battery_charge);
    const uint16_t battery_color = battery <= 0.2f ? ui::color::kBad
        : battery <= 0.5f ? ui::color::kWarn
        : ui::color::kGood;
    ui::ring(50, 71, 34, 8, battery, battery_color);
    ui::text(ui::percent(battery), 50, 67, ui::font_body(), kText, ui::Datum::middle_center);
    ui::text("BATTERY", 50, 81, ui::font_small(), kMuted, ui::Datum::middle_center);

    const String& title = nut_description.isEmpty() ? nut_name : nut_description;
    ui::text(ui::fit(title, kColumnWidth, ui::font_body()), kColumnX, 34, ui::font_body(), kText);
    ui::text(ui::fit(nut_name + "@" + nut_host, kColumnWidth, ui::font_small()), kColumnX, 47,
             ui::font_small(), ui::color::kDim);

    const float load = percentage(nut_load);
    ui::text("LOAD", kColumnX, 60, ui::font_small(), kMuted);
    ui::text(ui::percent(load), ui::kWidth - ui::kMargin, 60, ui::font_small(), kText,
             ui::Datum::middle_right);
    ui::bar(kColumnX, 66, kColumnWidth, 6, load, ui::level_color(load));

    draw_pair(83, "POWER", power_text());
    draw_pair(97, "INPUT",
              nut_input_voltage.isEmpty() ? String("-") : nut_input_voltage + " V");
    const long runtime = nut_runtime.toInt();
    if (runtime > 0) {
        draw_pair(111, "RUNTIME", ui::duration(runtime));
    } else {
        ui::text("TEMP", kColumnX, 111, ui::font_small(), kMuted);
        if (nut_temperature.isEmpty()) {
            ui::text("-", ui::kWidth - ui::kMargin, 111, ui::font_body(), kText,
                     ui::Datum::middle_right);
        } else {
            ui::temperature(nut_temperature, ui::kWidth - ui::kMargin, 111, ui::font_body(),
                            kText, ui::Datum::middle_right);
        }
    }

    static const ui::Hint hints[] = {{"R", "Refresh"}, {"ESC", "Home"}};
    ui::footer(hints);
    ui::present();
}

ServiceStatus status() {
    return network_service_status(nut_checked, nut_online);
}

void logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    gfx.fillRoundRect(x + 12, y + 2, 40, 60, 7, kAccent);
    gfx.fillRoundRect(x + 17, y + 8, 30, 22, 3, ui::color::kBackground);
    for (int bar = 0; bar < 3; ++bar) {
        gfx.fillRect(x + 21 + bar * 8, y + 13, 6, 12,
                     bar < 2 ? kAccent : ui::mix(kAccent, ui::color::kBackground, 80));
    }
    gfx.fillTriangle(x + 34, y + 36, x + 26, y + 47, x + 32, y + 47, ui::color::kBackground);
    gfx.fillTriangle(x + 30, y + 56, x + 38, y + 45, x + 32, y + 45, ui::color::kBackground);
}

void initialize() {
    refresh();
}

void open() {
    if (!nut_online) {
        reload();
    }
}

bool handle_key(char key) {
    if (key == 'r') {
        reload();
        return true;
    }
    return false;
}

bool tick() {
    refresh();
    return true;
}

}  // namespace

const ServiceExtension extension = {
    "NUT UPS",
    'n',
    kAccent,
    status,
    logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
    tick,
};

HOMELAB_REGISTER_EXTENSION(extension, 40)

}  // namespace nut_extension
