#include "extensions/ledstrip/ledstrip_extension.h"
#include "extensions/framework/extension_registry.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <math.h>

#include "extensions/extension_config.h"
#include "ui/ui.h"

// Optional compile-time default for the bridge address; Settings overrides it.
#ifndef HOMELAB_LEDSTRIP_HOST
#define HOMELAB_LEDSTRIP_HOST ""
#endif
#ifndef HOMELAB_LEDSTRIP_PORT
#define HOMELAB_LEDSTRIP_PORT 8780
#endif

namespace ledstrip_extension {
namespace {

using ui::color::kMuted;
using ui::color::kText;

constexpr uint16_t kAccent = ui::rgb(236, 72, 153);
// The bridge may need to scan and reconnect over Bluetooth before it answers.
constexpr uint16_t kTimeoutMs = 12000;
constexpr int kStaticMode = 0x41;
constexpr int kBrightnessStep = 10;
constexpr int kMinBrightness = 10;
constexpr int kMinSpeed = 1;
constexpr int kMaxSpeed = 31;
constexpr int kSwatchX = 46;
constexpr int kSwatchY = 66;
constexpr int kColumnX = 98;

// Built-in effects accepted by POST /api/mode, in cycling order.
constexpr uint8_t kEffects[] = {
    37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 54, 55, 56, 97, 98,
};

struct Preset {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

// Keys 1-8. The QHM strip has no separate white LEDs, so white is RGB.
constexpr Preset kPresets[] = {
    {255, 0, 0},   {255, 96, 0}, {255, 200, 0}, {0, 255, 0},
    {0, 255, 255}, {0, 0, 255},  {160, 0, 255}, {255, 255, 255},
};
constexpr size_t kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

struct StripState {
    bool connected = false;
    String name;
    bool on = false;
    int mode = 0;
    String mode_name;
    int speed = 8;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t w = 0;
};

String host;
uint16_t port = HOMELAB_LEDSTRIP_PORT;
StripState state;
bool checked = false;
bool online = false;
bool has_state = false;
bool busy = false;
String error;

// Colour and brightness the user is working with; the bridge reports RGB
// already scaled by brightness, so the unscaled base is kept here.
uint8_t base_r = 255;
uint8_t base_g = 0;
uint8_t base_b = 0;
// Rounding in the strip's scaled RGB is ignored when recovering the base colour.
constexpr int kColorTolerance = 4;
int brightness = 100;
int speed = 8;

// ------------------------------------------------------------- settings

void load_configuration() {
    host = HOMELAB_LEDSTRIP_HOST;
    port = HOMELAB_LEDSTRIP_PORT;
    Preferences preferences;
    if (!preferences.begin("ledstrip", true)) {
        return;
    }
    host = preferences.getString("host", host);
    port = preferences.getUShort("port", port);
    preferences.end();
}

void read_host(String& value) {
    load_configuration();
    value = host;
}

void write_host(const String& value) {
    host = value;
    Preferences preferences;
    if (preferences.begin("ledstrip", false)) {
        preferences.putString("host", value);
        preferences.end();
    }
}

void read_port(String& value) {
    load_configuration();
    value = String(port);
}

void write_port(const String& value) {
    port = static_cast<uint16_t>(constrain(value.toInt(), 1, 65535));
    Preferences preferences;
    if (preferences.begin("ledstrip", false)) {
        preferences.putUShort("port", port);
        preferences.end();
    }
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    if (capacity < 2) {
        return 0;
    }
    fields[0] = {"LED STRIP", "Host", false, false, read_host, write_host};
    fields[1] = {"LED STRIP", "Port", false, false, read_port, write_port};
    return 2;
}

// ------------------------------------------------------------- state

bool is_effect(int mode) {
    for (uint8_t effect : kEffects) {
        if (effect == mode) {
            return true;
        }
    }
    return false;
}

// Recovers the base colour and brightness from a reported static state.
void adopt_state() {
    speed = constrain(state.speed, kMinSpeed, kMaxSpeed);
    if (state.mode != kStaticMode) {
        return;
    }
    const uint8_t peak = max(state.r, max(state.g, state.b));
    if (peak == 0) {
        return;
    }
    brightness = constrain(static_cast<int>(lroundf(peak * 100.0f / 255.0f)), 1, 100);
    const int r = state.r * 255 / peak;
    const int g = state.g * 255 / peak;
    const int b = state.b * 255 / peak;
    // Keep the exact preset the user chose when the reported colour only differs
    // by brightness rounding, so its palette highlight stays stable.
    if (abs(r - base_r) > kColorTolerance || abs(g - base_g) > kColorTolerance ||
        abs(b - base_b) > kColorTolerance) {
        base_r = static_cast<uint8_t>(r);
        base_g = static_cast<uint8_t>(g);
        base_b = static_cast<uint8_t>(b);
    }
}

bool parse_state(const String& payload) {
    JsonDocument document;
    if (deserializeJson(document, payload)) {
        error = "Invalid response from bridge";
        return false;
    }
    state.connected = document["connected"] | false;
    state.name = document["name"] | "";
    state.on = document["on"] | false;
    state.mode = document["mode"] | 0;
    state.mode_name = document["mode_name"] | "";
    state.speed = document["speed"] | speed;
    state.r = document["r"] | 0;
    state.g = document["g"] | 0;
    state.b = document["b"] | 0;
    state.w = document["w"] | 0;
    has_state = true;
    adopt_state();
    return true;
}

// Sends one request to the bridge; every endpoint answers with the new state.
bool call(const char* path, const String& body) {
    checked = true;
    error = "";
    if (WiFi.status() != WL_CONNECTED) {
        error = "Wi-Fi disconnected";
        online = false;
        return false;
    }
    if (host.isEmpty()) {
        error = "Set the LED STRIP host in Settings.";
        online = false;
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(kTimeoutMs);
    http.setConnectTimeout(5000);
    if (!http.begin(client, "http://" + host + ":" + String(port) + path)) {
        error = "Invalid host";
        online = false;
        return false;
    }
    int code = 0;
    if (body.isEmpty()) {
        code = http.GET();
    } else {
        http.addHeader("Content-Type", "application/json");
        code = http.POST(body);
    }
    const String payload = code > 0 ? http.getString() : String();
    http.end();
    if (code != 200) {
        // 503 carries the Bluetooth error text, for example "strip not found".
        error = code < 0 ? HTTPClient::errorToString(code) : "HTTP " + String(code);
        if (code > 0 && !payload.isEmpty()) {
            error += ": " + payload;
        }
        online = false;
        return false;
    }
    online = parse_state(payload);
    return online;
}

void refresh() {
    load_configuration();
    call("/api/state", "");
}

void reload() {
    ui::loading("LED STRIP", kAccent, "Connecting to the strip...");
    refresh();
}

// ------------------------------------------------------------- drawing

uint16_t shown_color() {
    if (!state.on) {
        return ui::color::kSurfaceHigh;
    }
    if (state.mode == kStaticMode && state.r == 0 && state.g == 0 && state.b == 0 && state.w > 0) {
        const float level = state.w / 255.0f;
        return ui::rgb(255 * level, 214 * level, 170 * level);
    }
    return ui::rgb(state.r, state.g, state.b);
}

void draw_swatch() {
    lgfx::LovyanGFX& gfx = ui::gfx();
    if (state.on && is_effect(state.mode)) {
        static const uint16_t rainbow[] = {
            ui::rgb(255, 0, 0), ui::rgb(255, 160, 0), ui::rgb(255, 255, 0),
            ui::rgb(0, 220, 0), ui::rgb(0, 160, 255), ui::rgb(170, 0, 255)};
        for (size_t index = 0; index < 6; ++index) {
            gfx.fillArc(kSwatchX, kSwatchY, 34, 25, index * 60.0f, index * 60.0f + 58.0f,
                        rainbow[index]);
        }
        gfx.fillCircle(kSwatchX, kSwatchY, 22, ui::color::kSurface);
        ui::text("FX", kSwatchX, kSwatchY, ui::font_body(), kText, ui::Datum::middle_center);
        return;
    }
    const uint16_t color = shown_color();
    if (state.on) {
        gfx.fillCircle(kSwatchX, kSwatchY, 35, ui::mix(color, ui::color::kBackground, 70));
    }
    gfx.fillCircle(kSwatchX, kSwatchY, 30, color);
    gfx.drawCircle(kSwatchX, kSwatchY, 30, ui::color::kBorder);
    if (!state.on) {
        ui::text("OFF", kSwatchX, kSwatchY, ui::font_body(), kMuted, ui::Datum::middle_center);
    }
}

bool is_white() {
    return base_r == 255 && base_g == 255 && base_b == 255;
}

String mode_label() {
    if (state.mode == kStaticMode) {
        return is_white() ? "White" : "Color";
    }
    if (!state.mode_name.isEmpty()) {
        return state.mode_name;
    }
    return "Mode " + String(state.mode);
}

bool preset_active(size_t index) {
    const Preset& preset = kPresets[index];
    return state.on && state.mode == kStaticMode && preset.r == base_r &&
           preset.g == base_g && preset.b == base_b;
}

void draw_palette(int y) {
    lgfx::LovyanGFX& gfx = ui::gfx();
    constexpr int kSize = 14;
    constexpr int kGap = 3;
    for (size_t index = 0; index < kPresetCount; ++index) {
        const Preset& preset = kPresets[index];
        const int x = kColumnX + static_cast<int>(index) * (kSize + kGap);
        const uint16_t color = ui::rgb(preset.r, preset.g, preset.b);
        gfx.fillRoundRect(x, y, kSize, kSize, 3, color);
        if (preset_active(index)) {
            gfx.drawRoundRect(x - 2, y - 2, kSize + 4, kSize + 4, 4, kText);
        }
        ui::text(String(index + 1), x + kSize / 2, y + kSize + 7, ui::font_small(), kMuted,
                 ui::Datum::middle_center);
    }
}

void draw_controls() {
    const int right = ui::kWidth - ui::kMargin;
    ui::text(ui::fit(mode_label(), right - kColumnX, ui::font_body()), kColumnX, 34,
             ui::font_body(), kText);

    const bool dimmable = state.mode == kStaticMode || !state.on;
    ui::text("BRIGHT", kColumnX, 50, ui::font_small(), kMuted);
    ui::bar(kColumnX + 42, 47, 58, 6, brightness / 100.0f, dimmable ? kAccent : ui::color::kDim);
    ui::text(dimmable ? String(brightness) + "%" : String("-"), right, 50, ui::font_small(),
             kText, ui::Datum::middle_right);

    const bool effect = is_effect(state.mode);
    ui::text("SPEED", kColumnX, 64, ui::font_small(), kMuted);
    ui::bar(kColumnX + 42, 61, 58, 6,
            static_cast<float>(kMaxSpeed + 1 - speed) / kMaxSpeed,
            effect ? kAccent : ui::color::kDim);
    ui::text(String(speed), right, 64, ui::font_small(), kText, ui::Datum::middle_right);

    draw_palette(78);
    ui::text("- = speed", kSwatchX, 112, ui::font_small(), ui::color::kDim,
             ui::Datum::middle_center);
}

void draw() {
    ui::clear();
    ui::header("LED STRIP", kAccent);
    if (busy) {
        ui::header_pill("SENDING", ui::color::kWarn);
    } else if (!checked) {
        ui::header_pill("NOT CHECKED", ui::color::kWarn);
    } else if (!error.isEmpty()) {
        ui::header_pill("ERROR", ui::color::kBad);
    } else {
        ui::header_pill(state.on ? "ON" : "OFF", state.on ? ui::color::kGood : kMuted);
    }

    if (!has_state && !error.isEmpty()) {
        ui::message("Strip unavailable", error, ui::color::kBad);
        static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
        ui::footer(hints);
        ui::present();
        return;
    }

    draw_swatch();
    draw_controls();
    if (!error.isEmpty()) {
        ui::banner(ui::kContentBottom - 14, error, ui::color::kBad);
    }
    static const ui::Hint hints[] = {
        {ui::kKeyEnter, "Power"}, {ui::kKeyUpDown, "Dim"}, {"1-8", "Color"}, {"[ ]", "Effect"}};
    ui::footer(hints);
    ui::present();
}

// ------------------------------------------------------------- actions

// Shows the SENDING state before the blocking request.
bool send(const char* path, const String& body) {
    busy = true;
    draw();
    const bool ok = call(path, body);
    busy = false;
    return ok;
}

void apply_static() {
    send("/api/color", "{\"r\":" + String(base_r) + ",\"g\":" + String(base_g) +
                           ",\"b\":" + String(base_b) + ",\"brightness\":" +
                           String(brightness) + "}");
}

void apply_preset(size_t index) {
    base_r = kPresets[index].r;
    base_g = kPresets[index].g;
    base_b = kPresets[index].b;
    apply_static();
}

void adjust_brightness(int delta) {
    brightness = constrain(brightness + delta, kMinBrightness, 100);
    apply_static();
}

void apply_effect(int mode) {
    send("/api/mode", "{\"mode\":" + String(mode) + ",\"speed\":" + String(speed) + "}");
}

void step_effect(int delta) {
    constexpr int count = sizeof(kEffects) / sizeof(kEffects[0]);
    int position = -1;
    for (int index = 0; index < count; ++index) {
        if (kEffects[index] == state.mode) {
            position = index;
        }
    }
    position = position < 0 ? (delta > 0 ? 0 : count - 1)
                             : (position + delta + count) % count;
    apply_effect(kEffects[position]);
}

void adjust_speed(int delta) {
    speed = constrain(speed + delta, kMinSpeed, kMaxSpeed);
    if (is_effect(state.mode)) {
        apply_effect(state.mode);
    }
}

// ------------------------------------------------------------- callbacks

ServiceStatus status() {
    return network_service_status(checked, online);
}

void draw_logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    static const uint16_t leds[] = {
        ui::rgb(255, 40, 40), ui::rgb(255, 170, 0), ui::rgb(60, 220, 80),
        ui::rgb(40, 150, 255), ui::rgb(190, 70, 255)};
    gfx.fillRoundRect(x + 2, y + 24, 60, 18, 9, ui::color::kSurfaceHigh);
    for (int index = 0; index < 5; ++index) {
        const int cx = x + 12 + index * 10;
        gfx.fillCircle(cx, y + 33, 7, ui::mix(leds[index], ui::color::kSurface, 90));
        gfx.fillCircle(cx, y + 33, 4, leds[index]);
        gfx.drawWideLine(cx, y + 16, cx, y + 8 + (index % 2) * 3, 1.5f,
                         ui::mix(leds[index], ui::color::kSurface, 160));
        gfx.drawWideLine(cx, y + 50, cx, y + 58 - (index % 2) * 3, 1.5f,
                         ui::mix(leds[index], ui::color::kSurface, 160));
    }
}

void initialize() {
    refresh();
}

void open() {
    if (!online) {
        reload();
    }
}

bool handle_key(char key) {
    if (key >= '1' && key < static_cast<char>('1' + kPresetCount)) {
        apply_preset(static_cast<size_t>(key - '1'));
        return true;
    }
    switch (key) {
        case ext_key::kEnter:
        case ' ':
            send("/api/power", state.on ? "{\"on\":false}" : "{\"on\":true}");
            return true;
        case ext_key::kUp:
            adjust_brightness(kBrightnessStep);
            return true;
        case ext_key::kDown:
            adjust_brightness(-kBrightnessStep);
            return true;
        case ext_key::kRight:
        case ']':
            step_effect(1);
            return true;
        case '[':
            step_effect(-1);
            return true;
        case '=':
            adjust_speed(-1);
            return true;
        case '-':
            adjust_speed(1);
            return true;
        case 'r':
            reload();
            return true;
    }
    return false;
}

}  // namespace

const ServiceExtension extension = {
    "LED STRIP",
    'l',
    kAccent,
    status,
    draw_logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
};

HOMELAB_REGISTER_EXTENSION(extension, 50)

}  // namespace ledstrip_extension
