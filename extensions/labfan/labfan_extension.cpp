#include "extensions/labfan/labfan_extension.h"
#include "extensions/framework/extension_registry.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <math.h>

#include "extensions/extension_config.h"
#include "ui/ui.h"

// Optional compile-time default for the controller address; Settings overrides it.
// Use the IP address: the Cardputer does not resolve lanfan.local.
#ifndef HOMELAB_FAN_HOST
#define HOMELAB_FAN_HOST ""
#endif
#ifndef HOMELAB_FAN_PORT
#define HOMELAB_FAN_PORT 80
#endif

namespace labfan_extension {
namespace {

using ui::color::kMuted;
using ui::color::kText;

constexpr uint16_t kAccent = ui::rgb(56, 189, 248);
constexpr uint16_t kTimeoutMs = 4000;
constexpr int kManualStep = 5;
constexpr int kGaugeX = 50;
constexpr int kGaugeY = 66;
constexpr int kColumnX = 100;
constexpr int kRight = ui::kWidth - ui::kMargin;
// Curve chart inside the right column.
constexpr int kChartX = kColumnX;
constexpr int kChartY = 62;
constexpr int kChartW = kRight - kColumnX;
constexpr int kChartH = 38;
// The controller accepts 2 to 8 points, watts increasing, up to 5000 W (see its curve.h).
constexpr size_t kMaxPoints = 8;
constexpr size_t kMinPoints = 2;
constexpr float kMaxWatts = 5000;
constexpr int kPercentStep = 5;
constexpr float kWattsFine = 5;
constexpr float kWattsCoarse = 25;

struct CurvePoint {
    float watts;
    int percent;
};

struct FanState {
    bool manual = false;
    int percent = 0;
    int rpm = 0;
    bool failsafe = false;
    bool nut_ok = false;
    bool has_watts = false;
    float watts = 0;
    int age_s = 0;
    String ups;
    String nut_error;
    int manual_percent = 50;
    CurvePoint curve[kMaxPoints] = {{50, 20}, {300, 100}};
    size_t curve_count = 2;
    bool curve_editable = false;  // the controller firmware reports and accepts the curve as points
    int failsafe_percent = 100;
};

enum class View : uint8_t { Live, Curve };

String host;
uint16_t port = HOMELAB_FAN_PORT;
FanState fan;
bool checked = false;
bool online = false;
bool busy = false;
String error;
View view = View::Live;
String notice;  // result of the last curve action
bool notice_ok = true;

// The curve being edited; sent to the controller only when saved.
CurvePoint edit[kMaxPoints];
size_t edit_count = 0;
size_t edit_selected = 0;
bool edit_dirty = false;
float edit_max_watts = 350;

// ------------------------------------------------------------- settings

void load_configuration() {
    host = HOMELAB_FAN_HOST;
    port = HOMELAB_FAN_PORT;
    Preferences preferences;
    if (!preferences.begin("labfan", true)) {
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
    if (preferences.begin("labfan", false)) {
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
    if (preferences.begin("labfan", false)) {
        preferences.putUShort("port", port);
        preferences.end();
    }
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    if (capacity < 2) {
        return 0;
    }
    fields[0] = {"LAB FAN", "Host", false, false, read_host, write_host};
    fields[1] = {"LAB FAN", "Port", false, false, read_port, write_port};
    return 2;
}

// ------------------------------------------------------------- requests

String base_url() {
    return "http://" + host + ":" + String(port);
}

bool fail(const String& message) {
    error = message;
    online = false;
    return false;
}

bool ready() {
    checked = true;
    if (WiFi.status() != WL_CONNECTED) {
        return fail("Wi-Fi disconnected");
    }
    if (host.isEmpty()) {
        return fail("Set the LAB FAN host in Settings.");
    }
    return true;
}

bool parse_status(const String& payload) {
    JsonDocument document;
    if (deserializeJson(document, payload)) {
        return fail("Invalid response from controller");
    }
    fan.manual = document["mode"] == "manual";
    fan.percent = document["percent"] | 0;
    fan.rpm = document["rpm"] | 0;
    fan.failsafe = document["failsafe"] | false;
    JsonObjectConst nut = document["nut"];
    fan.nut_ok = nut["ok"] | false;
    fan.has_watts = nut["has_value"] | false;
    fan.watts = nut["watts"] | 0.0f;
    fan.age_s = nut["age_s"] | 0;
    fan.ups = nut["ups"] | "";
    fan.nut_error = nut["error"] | "";
    JsonObjectConst config = document["settings"];
    fan.manual_percent = config["manual_percent"] | fan.manual_percent;
    JsonArrayConst points = config["curve"];
    fan.curve_editable = !points.isNull();
    size_t count = 0;
    CurvePoint parsed[kMaxPoints];
    for (JsonObjectConst point : points) {
        if (count >= kMaxPoints) {
            break;
        }
        parsed[count++] = {point["w"] | 0.0f, point["p"] | 0};
    }
    if (!fan.curve_editable) {
        // Controller firmware from before custom curves: a line between two points. Shown, not editable.
        parsed[0] = {config["watts_low"] | 50.0f, config["percent_low"] | 20};
        parsed[1] = {config["watts_high"] | 300.0f, config["percent_high"] | 100};
        count = 2;
    }
    if (count >= kMinPoints) {
        for (size_t index = 0; index < count; ++index) {
            fan.curve[index] = parsed[index];
        }
        fan.curve_count = count;
    }
    fan.failsafe_percent = config["failsafe_percent"] | fan.failsafe_percent;
    error = "";
    online = true;
    return true;
}

bool refresh() {
    load_configuration();
    if (!ready()) {
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(kTimeoutMs);
    http.setConnectTimeout(kTimeoutMs);
    if (!http.begin(client, base_url() + "/api/status")) {
        return fail("Invalid host");
    }
    const int code = http.GET();
    const String payload = code == 200 ? http.getString() : String();
    http.end();
    if (code != 200) {
        return fail(code < 0 ? HTTPClient::errorToString(code) : "HTTP " + String(code));
    }
    return parse_status(payload);
}

// POST of a form to the controller; on refusal `reason` holds its own message (for example
// "curve: watts must be higher than the point before").
bool post_form(const char* path, const String& body, String& reason) {
    if (!ready()) {
        reason = error;
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(kTimeoutMs);
    http.setConnectTimeout(kTimeoutMs);
    if (!http.begin(client, base_url() + path)) {
        reason = "Invalid host";
        return false;
    }
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    const int code = http.POST(body);
    String payload = code > 0 ? http.getString() : String();
    http.end();
    if (code >= 200 && code < 300) {
        return true;
    }
    payload.trim();
    reason = code < 0 ? HTTPClient::errorToString(code) : payload.isEmpty() ? "HTTP " + String(code) : payload;
    return false;
}

// POST /api/mode answers 204 without a body, so the state is read back afterwards.
bool set_mode(bool manual, int percent) {
    if (!ready()) {
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(kTimeoutMs);
    http.setConnectTimeout(kTimeoutMs);
    if (!http.begin(client, base_url() + "/api/mode")) {
        return fail("Invalid host");
    }
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    String body = manual ? "mode=manual" : "mode=auto";
    if (manual) {
        body += "&percent=" + String(constrain(percent, 0, 100));
    }
    const int code = http.POST(body);
    http.end();
    if (code < 200 || code >= 300) {
        return fail(code < 0 ? HTTPClient::errorToString(code) : "HTTP " + String(code));
    }
    return refresh();
}

void reload() {
    ui::loading("LAB FAN", kAccent, "Reading fan controller...");
    refresh();
}

// ------------------------------------------------------------- drawing

// Fan percent at `watts` on a curve: straight between points, flat outside (as the controller does).
int curve_at(const CurvePoint* points, size_t count, float watts) {
    if (count == 0) {
        return 100;
    }
    if (watts <= points[0].watts) {
        return points[0].percent;
    }
    for (size_t index = 1; index < count; ++index) {
        if (watts <= points[index].watts) {
            const CurvePoint& from = points[index - 1];
            const CurvePoint& to = points[index];
            const float t = (watts - from.watts) / (to.watts - from.watts);
            return static_cast<int>(lroundf(from.percent + t * (to.percent - from.percent)));
        }
    }
    return points[count - 1].percent;
}

const char* mode_label() {
    if (!fan.manual && fan.failsafe) {
        return "FAILSAFE";
    }
    return fan.manual ? "MANUAL" : "AUTO";
}

uint16_t mode_color() {
    if (!fan.manual && fan.failsafe) {
        return ui::color::kBad;
    }
    return fan.manual ? ui::color::kWarn : ui::color::kGood;
}

void draw_gauge() {
    const float duty = fan.percent / 100.0f;
    ui::ring(kGaugeX, kGaugeY, 34, 8, duty, kAccent);
    ui::text(String(fan.percent) + "%", kGaugeX, kGaugeY - 4, ui::font_body(), kText,
             ui::Datum::middle_center);
    ui::text("DUTY", kGaugeX, kGaugeY + 10, ui::font_small(), kMuted, ui::Datum::middle_center);
    // The tach reads 0 when it is not wired, even though Noctua fans keep spinning.
    const bool no_tach = fan.rpm == 0 && fan.percent > 0;
    ui::text(no_tach ? String("no tach") : String(fan.rpm) + " rpm", kGaugeX, 111,
             ui::font_small(), no_tach ? ui::color::kDim : kText, ui::Datum::middle_center);
}

struct Chart {
    int x;
    int y;
    int w;
    int h;
};

int chart_x(const Chart& chart, float watts, float max_watts) {
    return chart.x + static_cast<int>(lroundf(constrain(watts / max_watts, 0.0f, 1.0f) * (chart.w - 1)));
}

int chart_y(const Chart& chart, int percent) {
    return chart.y + chart.h - 1 -
           static_cast<int>(lroundf(constrain(percent, 0, 100) / 100.0f * (chart.h - 1)));
}

// The plate, the 25/50/75 % lines and the curve: flat to the first point, straight between points,
// flat after the last.
void plot_curve(const Chart& chart, const CurvePoint* points, size_t count, float max_watts,
                uint16_t color) {
    lgfx::LovyanGFX& gfx = ui::gfx();
    ui::card(chart.x - 2, chart.y - 2, chart.w + 4, chart.h + 4);
    for (int level = 25; level < 100; level += 25) {
        gfx.drawFastHLine(chart.x, chart_y(chart, level), chart.w, ui::color::kSurfaceHigh);
    }
    int previous_x = chart.x;
    int previous_y = chart_y(chart, points[0].percent);
    for (size_t index = 0; index < count; ++index) {
        const int x = chart_x(chart, points[index].watts, max_watts);
        const int y = chart_y(chart, points[index].percent);
        gfx.drawWideLine(previous_x, previous_y, x, y, 1.0f, color);
        previous_x = x;
        previous_y = y;
    }
    gfx.drawWideLine(previous_x, previous_y, chart.x + chart.w - 1, previous_y, 1.0f, color);
}

// The vertical line at the UPS power now and a dot on the fan speed it gets.
void draw_operating_point(const Chart& chart, float max_watts, int percent) {
    lgfx::LovyanGFX& gfx = ui::gfx();
    const int x = chart_x(chart, fan.watts, max_watts);
    const int y = chart_y(chart, percent);
    gfx.drawFastVLine(x, chart.y, chart.h, ui::mix(kText, ui::color::kSurface, 60));
    gfx.fillCircle(x, y, 4, ui::mix(mode_color(), ui::color::kSurface, 90));
    gfx.fillCircle(x, y, 2, kText);
}

// Plots the auto curve (percent over UPS watts) with the current operating point.
void draw_curve() {
    lgfx::LovyanGFX& gfx = ui::gfx();
    const Chart chart = {kChartX, kChartY, kChartW, kChartH};
    const CurvePoint& first = fan.curve[0];
    const CurvePoint& last = fan.curve[fan.curve_count - 1];
    const float max_watts = max(max(last.watts * 1.25f, fan.has_watts ? fan.watts * 1.1f : 0.0f), 1.0f);
    plot_curve(chart, fan.curve, fan.curve_count, max_watts, fan.manual ? ui::color::kDim : kAccent);

    if (fan.manual) {
        const int y = chart_y(chart, fan.manual_percent);
        for (int x = kChartX; x < kChartX + kChartW; x += 6) {
            gfx.drawFastHLine(x, y, 3, ui::color::kWarn);
        }
    }
    if (fan.has_watts) {
        draw_operating_point(chart, max_watts,
                             fan.manual ? fan.percent : curve_at(fan.curve, fan.curve_count, fan.watts));
    }
    ui::text(String(lroundf(first.watts)) + "W", chart_x(chart, first.watts, max_watts),
             kChartY + kChartH + 8, ui::font_small(), kMuted, ui::Datum::middle_center);
    ui::text(String(lroundf(last.watts)) + "W", min(chart_x(chart, last.watts, max_watts), kRight - 12),
             kChartY + kChartH + 8, ui::font_small(), kMuted, ui::Datum::middle_center);
}

void draw_info() {
    ui::text("UPS", kColumnX, 34, ui::font_small(), kMuted);
    ui::text(fan.has_watts ? String(lroundf(fan.watts)) + " W" : String("-"), kRight, 34,
             ui::font_body(), kText, ui::Datum::middle_right);
    String source = fan.nut_ok ? fan.ups + "  " + String(fan.age_s) + "s ago" : fan.nut_error;
    ui::text(ui::fit(source, kRight - kColumnX, ui::font_small()), kColumnX, 49,
             ui::font_small(), fan.nut_ok ? ui::color::kDim : ui::color::kBad);
}

// ------------------------------------------------------------- curve editor

// A scale that stays put while the last point moves a little: rounded up to 50 W.
float editor_scale() {
    const float need = max(edit[edit_count - 1].watts * 1.25f, fan.has_watts ? fan.watts * 1.2f : 0.0f);
    return max(100.0f, ceilf(need / 50.0f) * 50.0f);
}

void open_editor() {
    if (!fan.curve_editable) {
        notice = "Update the controller firmware to edit the curve";
        notice_ok = false;
        return;
    }
    edit_count = fan.curve_count;
    for (size_t index = 0; index < edit_count; ++index) {
        edit[index] = fan.curve[index];
    }
    edit_selected = 0;
    edit_dirty = false;
    edit_max_watts = editor_scale();
    view = View::Curve;
}

void edit_changed() {
    edit_dirty = true;
    if (edit[edit_count - 1].watts > edit_max_watts * 0.9f) {
        edit_max_watts = editor_scale();
    }
}

void set_edit_percent(int percent) {
    edit[edit_selected].percent = constrain(percent, 0, 100);
    edit_changed();
}

// Moves the selected point sideways, never past a neighbour (watts must keep increasing).
void move_edit_watts(float delta) {
    CurvePoint& point = edit[edit_selected];
    const float lower = edit_selected > 0 ? edit[edit_selected - 1].watts + 1 : 0;
    const float upper = edit_selected + 1 < edit_count ? edit[edit_selected + 1].watts - 1 : kMaxWatts;
    if (lower > upper) {
        return;
    }
    const float next = constrain(point.watts + delta, lower, upper);
    if (next != point.watts) {
        point.watts = next;
        edit_changed();
    }
}

// Inserts a point after the selected one: halfway to the next, or 50 W past the last.
void add_edit_point() {
    notice_ok = false;
    if (edit_count >= kMaxPoints) {
        notice = "At most 8 points";
        return;
    }
    CurvePoint added;
    if (edit_selected + 1 < edit_count) {
        const CurvePoint& from = edit[edit_selected];
        const CurvePoint& to = edit[edit_selected + 1];
        if (to.watts - from.watts < 2) {
            notice = "No room here: move a neighbour first";
            return;
        }
        added = {roundf((from.watts + to.watts) / 2), (from.percent + to.percent) / 2};
    } else {
        const CurvePoint& last = edit[edit_count - 1];
        if (last.watts + 50 > kMaxWatts) {
            notice = "No room after the last point";
            return;
        }
        added = {last.watts + 50, last.percent};
    }
    for (size_t index = edit_count; index > edit_selected + 1; --index) {
        edit[index] = edit[index - 1];
    }
    edit[++edit_selected] = added;
    ++edit_count;
    edit_changed();
}

void delete_edit_point() {
    if (edit_count <= kMinPoints) {
        notice = "A curve needs at least 2 points";
        notice_ok = false;
        return;
    }
    for (size_t index = edit_selected; index + 1 < edit_count; ++index) {
        edit[index] = edit[index + 1];
    }
    --edit_count;
    edit_selected = min(edit_selected, edit_count - 1);
    edit_changed();
}

String watts_text(float watts) {
    return watts == floorf(watts) ? String(static_cast<int>(watts)) : String(watts, 1);
}

void draw();

void save_curve() {
    if (!edit_dirty) {
        view = View::Live;
        return;
    }
    String text;
    for (size_t index = 0; index < edit_count; ++index) {
        text += (index == 0 ? "" : ",") + watts_text(edit[index].watts) + ":" + String(edit[index].percent);
    }
    busy = true;
    draw();
    String reason;
    const bool saved = post_form("/api/settings", "curve=" + text, reason);
    busy = false;
    notice_ok = saved;
    if (saved) {
        edit_dirty = false;
        view = View::Live;
        notice = "Curve saved";
        refresh();
    } else {
        notice = reason;  // the controller says what it refused, for example "curve: watts must ..."
    }
}

void draw_curve_editor() {
    lgfx::LovyanGFX& gfx = ui::gfx();
    const Chart chart = {10, 32, 220, 58};
    plot_curve(chart, edit, edit_count, edit_max_watts, kAccent);
    for (size_t index = 0; index < edit_count; ++index) {
        const int x = chart_x(chart, edit[index].watts, edit_max_watts);
        const int y = chart_y(chart, edit[index].percent);
        if (index == edit_selected) {
            gfx.fillCircle(x, y, 6, ui::mix(kAccent, ui::color::kSurface, 90));
            gfx.fillCircle(x, y, 4, kText);
        } else {
            gfx.fillCircle(x, y, 2, kText);
        }
    }
    if (fan.has_watts) {
        draw_operating_point(chart, edit_max_watts, curve_at(edit, edit_count, fan.watts));
    }
    ui::text("0 W", chart.x, 98, ui::font_small(), ui::color::kDim);
    ui::text(String(lroundf(edit_max_watts)) + " W", chart.x + chart.w, 98, ui::font_small(),
             ui::color::kDim, ui::Datum::middle_right);

    if (!notice.isEmpty()) {
        ui::banner(ui::kContentBottom - 14, notice, notice_ok ? ui::color::kGood : ui::color::kBad);
        return;
    }
    const CurvePoint& point = edit[edit_selected];
    ui::text(String("Point ") + (edit_selected + 1) + "/" + edit_count, ui::kMargin, 110,
             ui::font_small(), kMuted);
    ui::text(watts_text(point.watts) + " W", 66, 110, ui::font_body(), kText);
    ui::text(String(point.percent) + " %", 128, 110, ui::font_body(), kAccent);
    ui::text("A add  D del", kRight, 110, ui::font_small(), ui::color::kDim, ui::Datum::middle_right);
}

void draw() {
    ui::clear();
    ui::header("LAB FAN", kAccent);
    if (busy) {
        ui::header_pill("SENDING", ui::color::kWarn);
    } else if (!error.isEmpty()) {
        ui::header_pill("ERROR", ui::color::kBad);
    } else if (view == View::Curve) {
        ui::header_pill(edit_dirty ? "UNSAVED" : "CURVE", edit_dirty ? ui::color::kWarn : kAccent);
    } else if (checked) {
        ui::header_pill(mode_label(), mode_color());
    }

    if (!online && !error.isEmpty()) {
        ui::message("Controller unavailable", error, ui::color::kBad);
        static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
        ui::footer(hints);
        ui::present();
        return;
    }

    if (view == View::Curve) {
        draw_curve_editor();
        static const ui::Hint editor_hints[] = {{ui::kKeyLeftRight, "Point"}, {ui::kKeyUpDown, "Fan %"},
                                                {"-=", "Watts"}, {ui::kKeyEnter, "Save"}};
        ui::footer(editor_hints);
        ui::present();
        return;
    }
    draw_gauge();
    draw_info();
    draw_curve();
    if (!error.isEmpty()) {
        ui::banner(ui::kContentBottom - 14, error, ui::color::kBad);
    } else if (!notice.isEmpty()) {
        ui::banner(ui::kContentBottom - 14, notice, notice_ok ? ui::color::kGood : ui::color::kBad);
    }
    static const ui::Hint hints[] = {
        {ui::kKeyEnter, "Auto/Man"}, {ui::kKeyUpDown, "Speed"}, {"0-9", "Set"}, {"C", "Curve"}};
    ui::footer(hints);
    ui::present();
}

// ------------------------------------------------------------- actions

void send_mode(bool manual, int percent) {
    busy = true;
    draw();
    set_mode(manual, percent);
    busy = false;
}

void set_manual(int percent) {
    send_mode(true, constrain(percent, 0, 100));
}

// ------------------------------------------------------------- callbacks

ServiceStatus status() {
    return network_service_status(checked, online);
}

void draw_logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    const int cx = x + 32;
    const int cy = y + 32;
    gfx.fillRoundRect(x + 2, y + 2, 60, 60, 10, ui::color::kSurfaceHigh);
    for (int corner = 0; corner < 4; ++corner) {
        gfx.fillCircle(x + 9 + (corner % 2) * 46, y + 9 + (corner / 2) * 46, 2,
                       ui::color::kSurface);
    }
    gfx.fillCircle(cx, cy, 27, ui::color::kSurface);
    for (int blade = 0; blade < 5; ++blade) {
        const float start = blade * 72.0f;
        gfx.fillArc(cx, cy, 24, 9, start, start + 44.0f, kAccent);
    }
    gfx.fillCircle(cx, cy, 8, ui::mix(kAccent, ui::color::kText, 150));
    gfx.fillCircle(cx, cy, 3, ui::color::kSurface);
}

void initialize() {
    refresh();
}

void open() {
    view = View::Live;
    notice = "";
    reload();
}

// In the editor the arrows pick and move points; Enter saves, Esc leaves without saving.
bool handle_curve_key(char key) {
    if (key >= '0' && key <= '9') {
        set_edit_percent(key == '0' ? 100 : (key - '0') * 10);
        return true;
    }
    switch (key) {
        case ext_key::kLeft:
            edit_selected = edit_selected > 0 ? edit_selected - 1 : 0;
            return true;
        case ext_key::kRight:
            edit_selected = min(edit_selected + 1, edit_count - 1);
            return true;
        case ext_key::kUp:
            set_edit_percent(edit[edit_selected].percent + kPercentStep);
            return true;
        case ext_key::kDown:
            set_edit_percent(edit[edit_selected].percent - kPercentStep);
            return true;
        case '=':
            move_edit_watts(kWattsFine);
            return true;
        case '-':
            move_edit_watts(-kWattsFine);
            return true;
        case ']':
            move_edit_watts(kWattsCoarse);
            return true;
        case '[':
            move_edit_watts(-kWattsCoarse);
            return true;
        case 'a':
            add_edit_point();
            return true;
        case 'd':
            delete_edit_point();
            return true;
        case ext_key::kEnter:
            save_curve();
            return true;
        case ext_key::kEscape:
            view = View::Live;
            return true;
    }
    return false;
}

bool handle_key(char key) {
    notice = "";
    if (view == View::Curve) {
        return handle_curve_key(key);
    }
    if (key >= '0' && key <= '9') {
        set_manual(key == '0' ? 100 : (key - '0') * 10);
        return true;
    }
    switch (key) {
        case ext_key::kEnter:
        case ' ':
            send_mode(!fan.manual, fan.manual_percent);
            return true;
        case 'a':
            send_mode(false, 0);
            return true;
        case 'm':
            set_manual(fan.manual_percent);
            return true;
        case 'c':
            open_editor();
            return true;
        case ext_key::kUp:
            set_manual((fan.manual ? fan.manual_percent : fan.percent) + kManualStep);
            return true;
        case ext_key::kDown:
            set_manual((fan.manual ? fan.manual_percent : fan.percent) - kManualStep);
            return true;
        case 'r':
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
    "LAB FAN",
    'f',
    kAccent,
    status,
    draw_logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
    tick,
};

HOMELAB_REGISTER_EXTENSION(extension, 55)

}  // namespace labfan_extension
