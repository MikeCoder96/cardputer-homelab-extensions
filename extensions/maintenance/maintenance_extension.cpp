#include "extensions/maintenance/maintenance_extension.h"
#include "extensions/framework/extension_registry.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <math.h>

#include "app/host.h"
#include "extensions/extension_config.h"
#include "ui/ui.h"

// Optional compile-time defaults for the dashboard address; Settings overrides them.
// The dashboard runs on the NUT host, so its address is the default.
#ifndef HOMELAB_MAINT_HOST
#ifdef HOMELAB_NUT_HOST
#define HOMELAB_MAINT_HOST HOMELAB_NUT_HOST
#else
#define HOMELAB_MAINT_HOST ""
#endif
#endif
#ifndef HOMELAB_MAINT_PORT
#define HOMELAB_MAINT_PORT 80
#endif

namespace maintenance_extension {
namespace {

using ui::color::kBad;
using ui::color::kGood;
using ui::color::kMuted;
using ui::color::kText;
using ui::color::kWarn;

constexpr uint16_t kAccent = ui::rgb(255, 149, 0);
constexpr uint16_t kTimeoutMs = 4000;
// The boot check waits this many seconds for the dashboard to finish its dry run.
constexpr uint8_t kCheckPolls = 45;
constexpr size_t kMaxTargets = 4;
constexpr size_t kMaxSteps = 4;
constexpr int kRight = ui::kWidth - ui::kMargin;
// The dashboard asks for one of these words before it starts a real run; the on-device Y/N
// dialog is the confirmation here, so the firmware supplies it.
constexpr const char* kConfirmShutdown = "SHUTDOWN";
constexpr const char* kConfirmReboot = "REBOOT";

struct Target {
    String id;
    String label;
    String host;
    bool selected = true;
};

struct Step {
    String id;
    String label;
    String state;
    String detail;
};

struct Run {
    bool present = false;
    String request_id;
    bool dry_run = false;
    bool reboot = false;  // the run restarts the hosts instead of shutting them down
    bool stale = false;
    String state;
    String message;
    Step steps[kMaxSteps];
    size_t step_count = 0;
    double countdown_left = -1;  // seconds left when the status was read, -1 when none
    uint32_t read_at_ms = 0;
};

enum class View : uint8_t { Plan, Run };

String dash_host;  // not `host`: that name is the shell's namespace (host::confirm)
uint16_t port = HOMELAB_MAINT_PORT;
String password;

Target targets[kMaxTargets];
size_t target_count = 0;
bool server_enabled = false;
bool waha_available = false;
bool waha_selected = false;
bool waha_seeded = false;
bool reboot_mode = false;  // the plan's choice, toggled with M: shut down or reboot
Run run;
double countdown_total = 0;  // longest countdown seen in the current run, for the progress bar
bool was_active = false;
bool checking = false;  // the boot dry run is in flight
String check_error;     // why the boot dry run could not run or finish

View view = View::Plan;
size_t cursor = 0;
bool checked = false;
bool online = false;
bool busy = false;
String error;        // dashboard unreachable or unusable
String notice;       // result of the last action
bool notice_ok = true;

// ------------------------------------------------------------- settings

void load_configuration() {
    dash_host = HOMELAB_MAINT_HOST;
    port = HOMELAB_MAINT_PORT;
    password = "";
    Preferences preferences;
    if (!preferences.begin("maint", true)) {
        return;
    }
    dash_host = preferences.getString("host", dash_host);
    port = preferences.getUShort("port", port);
    password = preferences.getString("pass", "");
    preferences.end();
}

void store_string(const char* key, const String& value) {
    Preferences preferences;
    if (preferences.begin("maint", false)) {
        preferences.putString(key, value);
        preferences.end();
    }
}

void read_host(String& value) {
    load_configuration();
    value = dash_host;
}

void write_host(const String& value) {
    dash_host = value;
    store_string("host", value);
}

void read_port(String& value) {
    load_configuration();
    value = String(port);
}

void write_port(const String& value) {
    port = static_cast<uint16_t>(constrain(value.toInt(), 1, 65535));
    Preferences preferences;
    if (preferences.begin("maint", false)) {
        preferences.putUShort("port", port);
        preferences.end();
    }
}

void read_password(String& value) {
    load_configuration();
    value = password;
}

void write_password(const String& value) {
    password = value;
    store_string("pass", value);
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    if (capacity < 3) {
        return 0;
    }
    fields[0] = {"MAINTENANCE", "Dashboard host", false, false, read_host, write_host};
    fields[1] = {"MAINTENANCE", "Dashboard port", false, false, read_port, write_port};
    // Visible while typing (the dashboard password is easy to mistype on this keyboard); the
    // Settings list still shows it as ********.
    fields[2] = {"MAINTENANCE", "Dashboard password", true, false, read_password, write_password,
                 0, 0, 0, nullptr, true};
    return 3;
}

// ------------------------------------------------------------- requests

String base_url() {
    return "http://" + dash_host + ":" + String(port);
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
    if (dash_host.isEmpty()) {
        return fail("Set the dashboard host in Settings.");
    }
    return true;
}

bool run_active() {
    return run.present &&
           (run.state == "checking" || run.state == "countdown" || run.state == "running");
}

// The dashboard answers with {"error": "..."} and a status code when it refuses.
String describe_failure(int code, const String& payload) {
    if (code < 0) {
        return HTTPClient::errorToString(code);
    }
    JsonDocument document;
    if (!deserializeJson(document, payload)) {
        const char* message = document["error"] | static_cast<const char*>(nullptr);
        if (message != nullptr) {
            return message;
        }
    }
    return "HTTP " + String(code);
}

void parse_run(JsonObjectConst status, double now) {
    run = Run();
    run.present = !status.isNull();
    if (!run.present) {
        return;
    }
    run.request_id = status["request_id"] | "";
    run.state = status["state"] | "";
    run.message = status["message"] | "";
    run.dry_run = status["dry_run"] | false;
    run.reboot = String(status["mode"] | "shutdown") == "reboot";
    run.stale = status["stale"] | false;
    const double until = status["countdown_until"] | 0.0;
    run.countdown_left = (until > 0 && now > 0) ? until - now : -1;
    run.read_at_ms = millis();
    for (JsonObjectConst step : status["steps"].as<JsonArrayConst>()) {
        if (run.step_count >= kMaxSteps) {
            break;
        }
        Step& entry = run.steps[run.step_count++];
        entry.id = step["id"] | "";
        entry.label = step["label"] | "";
        entry.state = step["state"] | "";
        entry.detail = step["detail"] | "";
    }
}

// Reads only the fields this screen shows: the run log would not fit in the ESP32's heap budget.
bool parse_snapshot(Stream& stream) {
    JsonDocument filter;
    filter["enabled"] = true;
    filter["now"] = true;
    filter["notify"]["waha"] = true;
    filter["notify"]["waha_default"] = true;
    filter["targets"][0]["id"] = true;
    filter["targets"][0]["label"] = true;
    filter["targets"][0]["host"] = true;
    filter["status"]["request_id"] = true;
    filter["status"]["state"] = true;
    filter["status"]["message"] = true;
    filter["status"]["dry_run"] = true;
    filter["status"]["mode"] = true;
    filter["status"]["stale"] = true;
    filter["status"]["countdown_until"] = true;
    filter["status"]["steps"][0]["id"] = true;
    filter["status"]["steps"][0]["label"] = true;
    filter["status"]["steps"][0]["state"] = true;
    filter["status"]["steps"][0]["detail"] = true;

    JsonDocument document;
    if (deserializeJson(document, stream, DeserializationOption::Filter(filter))) {
        return fail("Invalid response from the dashboard");
    }
    if (document["enabled"].isNull()) {
        return fail("This is not the maintenance API. Check host and port.");
    }

    server_enabled = document["enabled"] | false;
    Target next[kMaxTargets];
    size_t count = 0;
    for (JsonObjectConst item : document["targets"].as<JsonArrayConst>()) {
        if (count >= kMaxTargets) {
            break;
        }
        Target& entry = next[count++];
        entry.id = item["id"] | "";
        entry.label = item["label"] | "";
        entry.host = item["host"] | "";
        for (size_t old = 0; old < target_count; ++old) {
            if (targets[old].id == entry.id) {
                entry.selected = targets[old].selected;  // keep the user's choice across refreshes
            }
        }
    }
    for (size_t index = 0; index < kMaxTargets; ++index) {
        targets[index] = next[index];
    }
    target_count = count;

    waha_available = document["notify"]["waha"] | false;
    if (!waha_seeded) {
        waha_selected = waha_available && (document["notify"]["waha_default"] | false);
        waha_seeded = true;
    }
    if (!waha_available) {
        waha_selected = false;
    }

    parse_run(document["status"], document["now"] | 0.0);
    countdown_total = run.state == "countdown" ? max(countdown_total, run.countdown_left) : 0;
    if (run_active() && !was_active) {
        view = View::Run;  // a run started from somewhere else: show it
    }
    was_active = run_active();
    cursor = min(cursor, max<size_t>(target_count + (waha_available ? 1 : 0), 1) - 1);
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
    if (!http.begin(client, base_url() + "/api/maintenance")) {
        return fail("Invalid host");
    }
    const int code = http.GET();
    if (code != 200) {
        http.end();
        return fail(code < 0 ? HTTPClient::errorToString(code) : "HTTP " + String(code));
    }
    const bool parsed = parse_snapshot(http.getStream());
    http.end();
    return parsed;
}

void reload() {
    ui::loading("MAINT", kAccent, "Reading the dashboard...");
    refresh();
}

// Sends one JSON action. On refusal returns false with the dashboard's own message in `reason`.
bool post_action(const String& body, String& reason) {
    load_configuration();
    if (!ready()) {
        reason = error;
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(kTimeoutMs);
    http.setConnectTimeout(kTimeoutMs);
    if (!http.begin(client, base_url() + "/api/maintenance")) {
        reason = "Invalid host";
        return false;
    }
    http.addHeader("Content-Type", "application/json");
    const int code = http.POST(body);
    const String payload = code > 0 ? http.getString() : String();
    http.end();
    if (code < 200 || code >= 300) {
        reason = describe_failure(code, payload);
        return false;
    }
    return true;
}

// ------------------------------------------------------------- readiness

enum class Readiness : uint8_t { Unknown, Checking, Ready, NotReady };

// Derived from the latest dry run the dashboard reports (the boot check or one started with T).
Readiness readiness() {
    if (checking || (run_active() && run.dry_run)) {
        return Readiness::Checking;
    }
    if (!check_error.isEmpty()) {
        return Readiness::NotReady;
    }
    if (run.present && run.dry_run) {
        if (run.state == "done") {
            return Readiness::Ready;
        }
        if (run.state == "failed") {
            return Readiness::NotReady;
        }
    }
    return Readiness::Unknown;
}

// The dashboard's step details are sentences; the small screen gets the gist.
String short_detail(const String& detail) {
    if (detail.startsWith("API ok, ")) {  // "API ok, 3 guest(s) running"
        return detail.substring(8, detail.indexOf(' ', 8)) + " guest(s) up";
    }
    if (detail.startsWith("this host")) {
        return "this Pi, last";
    }
    if (detail.startsWith("token accepted")) {
        return "no Sys.Audit";
    }
    if (detail.startsWith("down, waiting")) {
        return "waiting to come back";
    }
    if (detail.startsWith("rebooted, back")) {
        return "back online";
    }
    if (detail.startsWith("rebooting in")) {
        return "restarting now";
    }
    return detail;
}

const Step* step_for(const String& id) {
    for (size_t index = 0; index < run.step_count; ++index) {
        if (run.steps[index].id == id) {
            return &run.steps[index];
        }
    }
    return nullptr;
}

// One line about the last dry run.
String check_line(uint16_t& color) {
    switch (readiness()) {
        case Readiness::Checking:
            color = kWarn;
            return "Checking hosts...";
        case Readiness::Ready: {
            size_t ready_hosts = 0;
            for (size_t index = 0; index < run.step_count; ++index) {
                ready_hosts += run.steps[index].state == "ready" ? 1 : 0;
            }
            color = kGood;
            return String("Ready to shut down ") + ready_hosts + (ready_hosts == 1 ? " host" : " hosts");
        }
        case Readiness::NotReady:
            color = kBad;
            if (!check_error.isEmpty()) {
                return check_error;
            }
            for (size_t index = 0; index < run.step_count; ++index) {
                if (run.steps[index].state == "failed") {
                    return run.steps[index].label + ": " + short_detail(run.steps[index].detail);
                }
            }
            return run.message.isEmpty() ? String("The check failed") : run.message;
        case Readiness::Unknown:
            break;
    }
    color = kMuted;
    return "";
}

// ------------------------------------------------------------- selection

size_t row_count() {
    return target_count + (waha_available ? 1 : 0);
}

size_t selected_count() {
    size_t count = 0;
    for (size_t index = 0; index < target_count; ++index) {
        count += targets[index].selected ? 1 : 0;
    }
    return count;
}

bool pi_selected() {
    for (size_t index = 0; index < target_count; ++index) {
        if (targets[index].selected && targets[index].id == "pi") {
            return true;
        }
    }
    return false;
}

String selected_names() {
    String names;
    for (size_t index = 0; index < target_count; ++index) {
        if (targets[index].selected) {
            names += (names.isEmpty() ? "" : ", ") + targets[index].label;
        }
    }
    return names;
}

void toggle_row(size_t row) {
    if (row < target_count) {
        targets[row].selected = !targets[row].selected;
    } else if (row == target_count && waha_available) {
        waha_selected = !waha_selected;
    }
}

// ------------------------------------------------------------- actions

void send_start(bool dry_run) {
    if (password.isEmpty()) {
        notice = "Set the dashboard password in Settings.";
        notice_ok = false;
        return;
    }
    check_error = "";
    if (selected_count() == 0) {
        notice = "Select at least one host.";
        notice_ok = false;
        return;
    }
    JsonDocument document;
    document["action"] = "start";
    JsonArray list = document["targets"].to<JsonArray>();
    for (size_t index = 0; index < target_count; ++index) {
        if (targets[index].selected) {
            list.add(targets[index].id);
        }
    }
    document["mode"] = reboot_mode ? "reboot" : "shutdown";
    document["dry_run"] = dry_run;
    if (waha_available) {
        document["waha"] = waha_selected;
    }
    document["password"] = password;
    if (!dry_run) {
        document["confirm"] = reboot_mode ? kConfirmReboot : kConfirmShutdown;
    }
    String body;
    serializeJson(document, body);

    busy = true;
    ui::loading("MAINT", kAccent, dry_run ? "Checking the hosts..." : "Sending the request...");
    String reason;
    notice_ok = post_action(body, reason);
    notice = notice_ok ? (dry_run ? "Dry run started" : reboot_mode ? "Reboot requested" : "Shutdown requested")
                       : reason;
    busy = false;
    if (notice_ok) {
        view = View::Run;
        delay(700);  // the executor picks the request up and writes its first status
    }
    refresh();
}

void run_start() {
    send_start(false);
}

// Dry run of every host right after boot (initialize() runs on the background check task), so
// the home carousel already says whether a shutdown would work. Dry runs announce nothing.
void boot_check() {
    check_error = "";
    if (!online || !server_enabled || target_count == 0 || run_active()) {
        return;
    }
    if (password.isEmpty()) {
        check_error = "Set the password in Settings";
        return;
    }
    JsonDocument document;
    document["action"] = "start";
    JsonArray list = document["targets"].to<JsonArray>();
    for (size_t index = 0; index < target_count; ++index) {
        list.add(targets[index].id);
    }
    document["dry_run"] = true;
    document["password"] = password;
    String body;
    serializeJson(document, body);

    const String before = run.request_id;
    checking = true;
    String reason;
    if (!post_action(body, reason)) {
        check_error = reason;
        checking = false;
        return;
    }
    bool finished = false;
    for (uint8_t attempt = 0; attempt < kCheckPolls && !finished; ++attempt) {
        delay(1000);
        if (!refresh()) {
            check_error = error;
            break;
        }
        finished = run.request_id != before && !run_active();
    }
    if (!finished && check_error.isEmpty()) {
        check_error = "The check did not finish in time";
    }
    checking = false;
}

void ask_start() {
    if (selected_count() == 0) {
        notice = "Select at least one host.";
        notice_ok = false;
        return;
    }
    const char* note = pi_selected() ? (reboot_mode ? "Includes the Pi: it restarts last."
                                                    : "Includes the Pi: it stays off until power-cycled.")
                                     : "A countdown starts first. Stop it with Enter.";
    host::confirm({
        reboot_mode ? "REBOOT" : "SHUTDOWN",
        selected_names(),
        note,
        "START",
        run_start,
    });
}

void cancel_run() {
    busy = true;
    ui::loading("MAINT", kAccent, "Cancelling...");
    String reason;
    notice_ok = post_action("{\"action\":\"cancel\"}", reason);
    notice = notice_ok ? "Cancel requested" : reason;
    busy = false;
    refresh();
}

// ------------------------------------------------------------- drawing

uint16_t state_color(const String& state) {
    if (state == "done") {
        return kGood;
    }
    if (state == "failed") {
        return kBad;
    }
    if (state == "running" || state == "checking" || state == "countdown") {
        return kWarn;
    }
    if (state == "ready") {
        return ui::color::kInfo;
    }
    return kMuted;
}

int seconds_left() {
    if (run.countdown_left < 0) {
        return -1;
    }
    const double elapsed = (millis() - run.read_at_ms) / 1000.0;
    return max(0, static_cast<int>(ceil(run.countdown_left - elapsed)));
}

const char* run_pill(uint16_t& color) {
    color = state_color(run.state);
    if (run.state == "done" && run.dry_run) {
        return "DRY OK";
    }
    if (run.state == "countdown") {
        return "COUNTDOWN";
    }
    if (run.state == "running") {
        return "RUNNING";
    }
    if (run.state == "checking") {
        return "CHECKING";
    }
    if (run.state == "failed") {
        return "FAILED";
    }
    if (run.state == "cancelled") {
        return "CANCELLED";
    }
    return "DONE";
}

// What a step looks like: its word and colour. In a real run a checked step is queued, not "ready".
struct Look {
    const char* word;
    uint16_t color;
};

Look step_look(const String& state, bool dry_run, bool reboot = false) {
    if (state == "ready") {
        return dry_run ? Look{"READY", kGood} : Look{"QUEUED", ui::color::kInfo};
    }
    if (state == "checking") {
        return {"CHECKING", kWarn};
    }
    if (state == "running") {
        return {reboot ? "REBOOTING" : "SHUTTING DOWN", kWarn};
    }
    if (state == "done") {
        return {reboot ? "REBOOTED" : "OFF", kGood};
    }
    if (state == "failed") {
        return {"FAILED", kBad};
    }
    if (state == "skipped") {
        return {"SKIPPED", kMuted};
    }
    if (state == "cancelled") {
        return {"STOPPED", kWarn};
    }
    return {"WAITING", kMuted};
}

void draw_checkbox(int cx, int cy, int size, bool on) {
    auto& g = ui::gfx();
    const int half = size / 2;
    if (on) {
        g.fillRoundRect(cx - half, cy - half, size, size, 3, kAccent);
        g.drawLine(cx - 3, cy, cx - 1, cy + 2, ui::color::kBackground);
        g.drawLine(cx - 3, cy + 1, cx - 1, cy + 3, ui::color::kBackground);
        g.drawLine(cx - 1, cy + 2, cx + 3, cy - 3, ui::color::kBackground);
        g.drawLine(cx - 1, cy + 3, cx + 3, cy - 2, ui::color::kBackground);
    } else {
        g.drawRoundRect(cx - half, cy - half, size, size, 3, ui::color::kDim);
    }
}

// A quarter-turn spinner arc; angles are kept inside 0..360 because the arc fill does not wrap.
void draw_spinner(int cx, int cy, uint16_t color) {
    auto& g = ui::gfx();
    g.fillArc(cx, cy, 7, 5, 0.0f, 360.0f, ui::color::kSurfaceHigh);
    const float start = static_cast<float>((millis() / 1000) % 4) * 90.0f;
    const float end = start + 100.0f;
    if (end <= 360.0f) {
        g.fillArc(cx, cy, 7, 5, start, end, color);
    } else {
        g.fillArc(cx, cy, 7, 5, start, 360.0f, color);
        g.fillArc(cx, cy, 7, 5, 0.0f, end - 360.0f, color);
    }
}

void draw_step_icon(int cx, int cy, const String& state, bool dry_run) {
    auto& g = ui::gfx();
    const uint16_t background = ui::color::kBackground;
    if (state == "running" || state == "checking") {
        draw_spinner(cx, cy, kWarn);
    } else if (state == "done") {
        g.fillCircle(cx, cy, 7, kGood);
        g.drawLine(cx - 3, cy, cx - 1, cy + 2, background);
        g.drawLine(cx - 3, cy + 1, cx - 1, cy + 3, background);
        g.drawLine(cx - 1, cy + 2, cx + 3, cy - 3, background);
        g.drawLine(cx - 1, cy + 3, cx + 3, cy - 2, background);
    } else if (state == "failed") {
        g.fillCircle(cx, cy, 7, kBad);
        g.drawLine(cx - 3, cy - 3, cx + 3, cy + 3, background);
        g.drawLine(cx - 3, cy + 3, cx + 3, cy - 3, background);
        g.drawLine(cx - 2, cy - 3, cx + 3, cy + 2, background);
        g.drawLine(cx - 3, cy + 2, cx + 2, cy - 3, background);
    } else {
        const uint16_t color = step_look(state, dry_run).color;
        g.fillArc(cx, cy, 7, 5, 0.0f, 360.0f, state == "ready" ? color : ui::color::kDim);
        if (state == "ready") {
            g.fillCircle(cx, cy, 2, color);
        } else if (state == "cancelled") {
            g.fillRect(cx - 2, cy - 2, 5, 5, kWarn);
        }
    }
}

constexpr int kPlanRowHeight = 23;
constexpr int kPlanRowStep = kPlanRowHeight + 2;
constexpr int kStripTop = ui::kContentTop + 3 * kPlanRowStep + 1;
constexpr int kStripHeight = 14;
constexpr int kStripMessageLeft = 96;

// One device: checkbox, name, and on the right its state with a short detail underneath.
void draw_target_row(size_t row, int y) {
    const Target& target = targets[row];
    if (row == cursor) {
        ui::row_highlight(y, kPlanRowHeight, kAccent);
    } else {
        ui::card(4, y, ui::kWidth - 12, kPlanRowHeight);
    }
    const int middle = y + kPlanRowHeight / 2;
    draw_checkbox(17, middle, 12, target.selected);
    ui::text(target.label, 31, middle, ui::font_body(), target.selected ? kText : kMuted);

    const Step* step = step_for(target.id);
    const char* word = "NOT CHECKED";
    uint16_t color = kMuted;
    String detail = target.host.isEmpty() ? String("this Pi") : target.host;
    if (!target.selected) {
        word = "EXCLUDED";
        color = ui::color::kDim;
    } else if (step != nullptr) {
        const Look look = step_look(step->state, run.dry_run, run.reboot);
        word = look.word;
        color = look.color;
        if (!step->detail.isEmpty()) {
            detail = short_detail(step->detail);
        }
    }
    const int word_width = ui::gfx().textWidth(word, ui::font_small());
    ui::text(word, kRight - 4, y + 8, ui::font_small(), color, ui::Datum::middle_right);
    ui::gfx().fillCircle(kRight - 4 - word_width - 6, y + 8, 2, color);
    ui::text(ui::fit(detail, 100, ui::font_small()), kRight - 4, y + 17, ui::font_small(),
             ui::color::kDim, ui::Datum::middle_right);
}

// Bottom strip: the WhatsApp choice on the left, the last result or notice on the right.
void draw_plan_strip() {
    const int y = kStripTop;
    const int middle = y + kStripHeight / 2;
    int message_left = ui::kMargin;
    if (waha_available) {
        auto& g = ui::gfx();
        if (cursor == target_count) {
            g.fillRoundRect(4, y, kStripMessageLeft - 8, kStripHeight, 4, ui::color::kSurfaceHigh);
            g.fillRoundRect(4, y + 3, 3, kStripHeight - 6, 1, kAccent);
        }
        draw_checkbox(17, middle, 10, waha_selected);
        ui::text("WhatsApp", 27, middle, ui::font_small(), waha_selected ? kText : kMuted);
        message_left = kStripMessageLeft;
    }
    uint16_t color = kMuted;
    String message = notice;
    if (!message.isEmpty()) {
        color = notice_ok ? kGood : kBad;
    } else {
        message = check_line(color);
    }
    if (message.isEmpty() && run.present) {
        message = String("Last run: ") + run.state;
    }
    if (!message.isEmpty()) {
        ui::gfx().fillCircle(message_left + 3, middle, 2, color);
        ui::text(ui::fit(message, kRight - message_left - 10, ui::font_small()), message_left + 10,
                 middle, ui::font_small(), color);
    }
}

void draw_plan() {
    for (size_t row = 0; row < target_count; ++row) {
        draw_target_row(row, ui::kContentTop + static_cast<int>(row) * kPlanRowStep);
    }
    draw_plan_strip();
    static const ui::Hint hints[] = {{ui::kKeyEnter, "Toggle"}, {"T", "Test"}, {"S", "Start"}, {"M", "Mode"}};
    ui::footer(hints);
}

constexpr int kStripCardHeight = 28;
constexpr int kRunRowTop = ui::kContentTop + kStripCardHeight + 4;
constexpr int kRunRowHeight = 17;

// The headline card of a run: what is happening now and, below, its detail or the countdown bar.
void draw_run_status() {
    const int top = ui::kContentTop;
    ui::card(4, top, ui::kWidth - 12, kStripCardHeight);
    String headline;
    String detail;
    uint16_t color = kMuted;
    const Step* failed = nullptr;
    const Step* active = nullptr;
    for (size_t index = 0; index < run.step_count; ++index) {
        if (run.steps[index].state == "failed" && failed == nullptr) {
            failed = &run.steps[index];
        }
        if (run.steps[index].state == "running") {
            active = &run.steps[index];
        }
    }
    const int left = run.state == "countdown" ? seconds_left() : -1;
    if (run.state == "countdown" && left >= 0) {
        headline = String("Starts in ") + left + " s";
        color = kWarn;
    } else if (run.state == "checking") {
        headline = "Checking hosts...";
        color = kWarn;
    } else if (run.state == "running") {
        headline = active != nullptr ? String(run.reboot ? "Rebooting " : "Shutting down ") + active->label
                                     : String("Working...");
        detail = active != nullptr ? short_detail(active->detail) : run.message;
        color = kWarn;
    } else if (run.state == "failed") {
        headline = failed != nullptr ? String("Stopped at ") + failed->label : String("Run failed");
        detail = failed != nullptr ? short_detail(failed->detail) : run.message;
        color = kBad;
    } else if (run.state == "cancelled") {
        headline = "Stopped";
        detail = run.message;
        color = kWarn;
    } else if (run.dry_run) {
        headline = "Dry run OK";
        detail = run.reboot ? "Nothing was rebooted" : "Nothing was shut down";
        color = kGood;
    } else {
        headline = run.reboot ? "All rebooted" : "All shut down";
        detail = run.message;
        color = kGood;
    }
    if (run.stale) {
        detail = "Maintenance service not answering";
        color = kBad;
    } else if (!notice.isEmpty() && !notice_ok) {
        detail = notice;
    }
    ui::text(ui::fit(headline, ui::kWidth - 32, ui::font_body()), 12, top + 9, ui::font_body(), color);
    if (run.state == "countdown" && left >= 0 && countdown_total > 0) {
        ui::bar(12, top + 20, ui::kWidth - 28, 4, static_cast<float>(left / countdown_total), kWarn);
    } else if (!detail.isEmpty()) {
        const uint16_t detail_color = (run.stale || (!notice.isEmpty() && !notice_ok)) ? kBad : kMuted;
        ui::text(ui::fit(detail, ui::kWidth - 32, ui::font_small()), 12, top + 21, ui::font_small(),
                 detail_color);
    }
}

void draw_run() {
    draw_run_status();
    const size_t shown = min<size_t>(run.step_count, 3);
    for (size_t index = 0; index < shown; ++index) {
        const Step& step = run.steps[index];
        const int y = kRunRowTop + static_cast<int>(index) * (kRunRowHeight + 2);
        const Look look = step_look(step.state, run.dry_run, run.reboot);
        if (step.state == "running") {
            ui::row_highlight(y, kRunRowHeight, look.color);
        } else {
            ui::card(4, y, ui::kWidth - 12, kRunRowHeight);
        }
        const int middle = y + kRunRowHeight / 2;
        draw_step_icon(17, middle, step.state, run.dry_run);
        ui::text(step.label, 31, middle, ui::font_body(), step.state == "skipped" ? kMuted : kText);
        ui::text(look.word, kRight - 4, middle, ui::font_small(), look.color, ui::Datum::middle_right);
    }
    static const ui::Hint active[] = {{ui::kKeyEnter, "Stop"}, {"R", "Refresh"}, {ui::kKeyBack, "Plan"}, {"ESC", "Home"}};
    static const ui::Hint finished[] = {{"R", "Refresh"}, {ui::kKeyBack, "Plan"}, {"ESC", "Home"}};
    if (run_active()) {
        ui::footer(active);
    } else {
        ui::footer(finished);
    }
}

// What the screen is about to do (plan) or is doing (run), next to the title.
void draw_mode_chip(int x) {
    const bool reboot = view == View::Run && run.present ? run.reboot : reboot_mode;
    ui::pill(x, ui::kHeaderHeight / 2, reboot ? "REBOOT" : "SHUTDOWN", reboot ? kWarn : kBad,
             ui::Datum::middle_left);
}

void draw() {
    ui::clear();
    const int title_width = ui::header("MAINT", kAccent);
    if (online && server_enabled) {
        draw_mode_chip(12 + title_width + 8);
    }
    uint16_t pill_color = kGood;
    if (busy) {
        ui::header_pill("SENDING", kWarn);
    } else if (!error.isEmpty()) {
        ui::header_pill("ERROR", kBad);
    } else if (view == View::Run && run.present) {
        const char* label = run_pill(pill_color);
        ui::header_pill(label, pill_color);
    } else if (run_active() && !run.dry_run) {
        ui::header_pill("RUNNING", kWarn);
    } else if (checked) {
        switch (readiness()) {
            case Readiness::Ready:
                ui::header_pill("READY", kGood);
                break;
            case Readiness::NotReady:
                ui::header_pill("NOT READY", kBad);
                break;
            case Readiness::Checking:
                ui::header_pill("CHECKING", kWarn);
                break;
            case Readiness::Unknown:
                ui::header_pill("ONLINE", kGood);
                break;
        }
    }

    if (!online && !error.isEmpty()) {
        ui::message("Dashboard unavailable", error, kBad);
        static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
        ui::footer(hints);
        ui::present();
        return;
    }
    if (!server_enabled) {
        ui::message("Not set up", "homelab-maint is not configured on the Pi.", kWarn);
        static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
        ui::footer(hints);
        ui::present();
        return;
    }
    if (view == View::Run && run.present) {
        draw_run();
    } else {
        draw_plan();
    }
    ui::present();
}

// ------------------------------------------------------------- callbacks

// The carousel says READY only after a dry run passed, ERROR when it did not.
ServiceStatus status() {
    const ServiceStatus base = network_service_status(checked, online);
    if (base != ServiceStatus::Online) {
        return base;
    }
    switch (readiness()) {
        case Readiness::Ready:
            return ServiceStatus::Ready;
        case Readiness::NotReady:
            return ServiceStatus::Error;
        case Readiness::Checking:
            return ServiceStatus::NotChecked;
        case Readiness::Unknown:
            break;
    }
    return ServiceStatus::Online;
}

// A power symbol on a plate: the ring is drawn in two arcs so the gap sits at the top.
void draw_logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    const int cx = x + 32;
    const int cy = y + 33;
    gfx.fillRoundRect(x + 2, y + 2, 60, 60, 10, ui::color::kSurfaceHigh);
    gfx.fillArc(cx, cy, 21, 15, 300.0f, 360.0f, kAccent);
    gfx.fillArc(cx, cy, 21, 15, 0.0f, 240.0f, kAccent);
    gfx.fillRoundRect(cx - 3, y + 8, 6, 26, 3, kAccent);
    gfx.fillCircle(x + 52, y + 12, 3, ui::color::kSurface);
}

void initialize() {
    if (refresh()) {
        boot_check();
    }
}

void open() {
    view = View::Plan;
    cursor = 0;
    notice = "";
    reload();
    if (run_active()) {
        view = View::Run;
    }
}

bool handle_key(char key) {
    if (!online) {
        if (key == 'r') {
            reload();
            return true;
        }
        return false;
    }
    if (view == View::Run) {
        switch (key) {
            case 'r':
                reload();
                return true;
            case ext_key::kEnter:  // stops a running shutdown; otherwise back to the plan
                if (run_active()) {
                    cancel_run();
                    return true;
                }
                view = View::Plan;
                notice = "";
                return true;
            case ext_key::kLeft:
                view = View::Plan;
                notice = "";
                return true;
        }
        return false;
    }
    const size_t rows = row_count();
    switch (key) {
        case ext_key::kUp:
            if (rows > 0) {
                cursor = (cursor + rows - 1) % rows;
            }
            return true;
        case ext_key::kDown:
            if (rows > 0) {
                cursor = (cursor + 1) % rows;
            }
            return true;
        case ext_key::kEnter:
        case ' ':
            toggle_row(cursor);
            return true;
        case 'm':
            reboot_mode = !reboot_mode;
            notice = "";
            return true;
        case 'w':
            if (waha_available) {
                waha_selected = !waha_selected;
            }
            return true;
        case 't':
            send_start(true);
            return true;
        case 's':
            notice = "";
            ask_start();
            return true;
        case 'v':
            if (run.present) {
                view = View::Run;
            }
            return true;
        case 'r':
            notice = "";
            reload();
            return true;
    }
    return false;
}

bool tick() {
    refresh();
    return true;
}

// While a run is going, refresh every second so the countdown and the steps stay current. When the
// dashboard stops answering (the Pi shuts itself down last) fall back to the normal interval,
// because each failed request blocks for its timeout.
uint32_t tick_interval() {
    return online && run_active() ? 1000 : 0;
}

}  // namespace

const ServiceExtension extension = {
    "MAINTENANCE",
    'x',
    kAccent,
    status,
    draw_logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
    tick,
    tick_interval,
};

HOMELAB_REGISTER_EXTENSION(extension, 45)

}  // namespace maintenance_extension
