#include "extensions/omv/omv_extension.h"
#include "extensions/framework/extension_registry.h"

#include <Preferences.h>

#include "extensions/extension_config.h"
#include "extensions/omv/omv_client.h"
#include "ui/ui.h"

namespace omv_extension {
namespace {

using ui::color::kBad;
using ui::color::kMuted;
using ui::color::kText;

constexpr uint16_t kAccent = ui::rgb(90, 170, 230);
constexpr int kGaugeX = 50;
constexpr int kGaugeY = 71;
constexpr int kGaugeRadius = 34;
constexpr int kColumnX = 100;
constexpr int kColumnWidth = ui::kWidth - ui::kMargin - kColumnX;
constexpr float kDiskWarnCelsius = 45.0f;
constexpr float kDiskCriticalCelsius = 55.0f;

enum class View : uint8_t {
    Overview,
    Filesystems,
    Disks,
};

omv::Client client;
omv::FilesystemStatus filesystems[24];
omv::ShareStatus shares[48];
omv::DiskStatus disks[24];
size_t filesystem_count = 0;
size_t share_count = 0;
size_t disk_count = 0;
size_t selected_filesystem = 0;
size_t selected_disk = 0;
View view = View::Overview;
bool checked = false;
bool online = false;

// The OMV login lives in this extension's own Preferences namespace. Devices set up before the
// extension left the firmware kept it in the shell's "homelab" namespace (omv_user, omv_pass); it
// is moved over the first time it is read.
String username;
String password;
bool login_loaded = false;

void load_login() {
    if (login_loaded) {
        return;
    }
    login_loaded = true;
    Preferences preferences;
    bool stored = false;
    if (preferences.begin("omv", true)) {
        stored = preferences.isKey("user");
        username = preferences.getString("user", "");
        password = preferences.getString("pass", "");
        preferences.end();
    }
    if (stored) {
        return;
    }
    if (preferences.begin("homelab", false)) {
        username = preferences.getString("omv_user", "");
        password = preferences.getString("omv_pass", "");
        preferences.remove("omv_user");
        preferences.remove("omv_pass");
        preferences.end();
    }
    if (!username.isEmpty() || !password.isEmpty()) {
        if (preferences.begin("omv", false)) {
            preferences.putString("user", username);
            preferences.putString("pass", password);
            preferences.end();
        }
    }
}

void store_login() {
    Preferences preferences;
    if (preferences.begin("omv", false)) {
        preferences.putString("user", username);
        preferences.putString("pass", password);
        preferences.end();
    }
}

String error;

uint64_t used_bytes(const omv::FilesystemStatus& filesystem) {
    return filesystem.size - min(filesystem.size, filesystem.available);
}

float used_fraction(const omv::FilesystemStatus& filesystem) {
    if (filesystem.percentage >= 0) {
        return constrain(filesystem.percentage, 0, 100) / 100.0f;
    }
    return ui::ratio(used_bytes(filesystem), filesystem.size);
}

String filesystem_name(const omv::FilesystemStatus& filesystem) {
    if (!filesystem.label.isEmpty()) {
        return filesystem.label;
    }
    const int slash = filesystem.device.lastIndexOf('/');
    return slash >= 0 ? filesystem.device.substring(slash + 1) : filesystem.device;
}

String filesystem_shares(const omv::FilesystemStatus& filesystem) {
    String names;
    for (size_t index = 0; index < share_count; ++index) {
        const omv::ShareStatus& share = shares[index];
        const bool same_device = !share.device.isEmpty() && share.device == filesystem.device;
        const bool inside_mount = !share.absolute_path.isEmpty() &&
                                  share.absolute_path.startsWith(filesystem.mountpoint);
        if (!same_device && !inside_mount) {
            continue;
        }
        if (!names.isEmpty()) {
            names += ", ";
        }
        names += share.name;
    }
    return names.isEmpty() ? String("none") : names;
}

String short_device(const String& device) {
    const int slash = device.lastIndexOf('/');
    return slash >= 0 ? device.substring(slash + 1) : device;
}

void refresh_data() {
    load_login();
    online = client.refresh(
        username, password,
        filesystems, sizeof(filesystems) / sizeof(filesystems[0]), filesystem_count,
        shares, sizeof(shares) / sizeof(shares[0]), share_count,
        disks, sizeof(disks) / sizeof(disks[0]), disk_count);
    checked = true;
    error = online ? "" : client.last_error();
    if (selected_filesystem >= filesystem_count) {
        selected_filesystem = filesystem_count == 0 ? 0 : filesystem_count - 1;
    }
    if (selected_disk >= disk_count) {
        selected_disk = disk_count == 0 ? 0 : disk_count - 1;
    }
}

void reload() {
    ui::loading("STORAGE", kAccent, "Loading storage status...");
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

void draw_gauge(float fraction, uint16_t color, const String& value, const char* caption) {
    ui::ring(kGaugeX, kGaugeY, kGaugeRadius, 8, fraction, color);
    ui::text(value, kGaugeX, kGaugeY - 4, ui::font_body(), kText, ui::Datum::middle_center);
    ui::text(caption, kGaugeX, kGaugeY + 10, ui::font_small(), kMuted,
             ui::Datum::middle_center);
}

void draw_pair(int y, const char* label, const String& value, uint16_t color = kText) {
    ui::text(label, kColumnX, y, ui::font_small(), kMuted);
    ui::text(value, ui::kWidth - ui::kMargin, y, ui::font_body(), color,
             ui::Datum::middle_right);
}

void draw_overview() {
    ui::header("STORAGE", kAccent);
    if (draw_error()) {
        return;
    }
    ui::header_pill("ONLINE", ui::color::kGood);

    uint64_t total = 0;
    uint64_t available = 0;
    for (size_t index = 0; index < filesystem_count; ++index) {
        total += filesystems[index].size;
        available += filesystems[index].available;
    }
    const uint64_t used = total - min(total, available);
    const float fraction = ui::ratio(used, total);
    draw_gauge(fraction, ui::level_color(fraction), ui::percent(fraction), "USED");

    draw_pair(37, "USED", ui::bytes(used));
    draw_pair(55, "FREE", ui::bytes(available));
    ui::tile(kColumnX, 70, 62, 38, "VOLUMES", String(filesystem_count), kAccent);
    ui::tile(166, 70, 66, 38, "DISKS", String(disk_count), ui::color::kInfo);

    static const ui::Hint hints[] = {
        {"F", "Volumes"}, {"D", "Disks"}, {"R", "Refresh"}, {"ESC", "Home"}};
    ui::footer(hints);
}

void draw_filesystem() {
    ui::header("VOLUME", kAccent);
    if (draw_error()) {
        return;
    }
    if (filesystem_count == 0) {
        ui::message("No volumes", "OpenMediaVault reported no mounted filesystems.",
                    ui::color::kWarn);
    } else {
        ui::header_counter(selected_filesystem, filesystem_count);
        const omv::FilesystemStatus& filesystem = filesystems[selected_filesystem];
        const float fraction = used_fraction(filesystem);
        const uint16_t color = ui::level_color(fraction);
        draw_gauge(fraction, color, ui::percent(fraction), "USED");

        ui::text(ui::fit(filesystem_name(filesystem), kColumnWidth - 34, ui::font_body()),
                 kColumnX, 36, ui::font_body(), kText);
        if (!filesystem.type.isEmpty() && filesystem.type != "-") {
            ui::pill(ui::kWidth - ui::kMargin, 36, filesystem.type.c_str(), kAccent,
                     ui::Datum::middle_right);
        }
        ui::text(ui::fit(filesystem.mountpoint, kColumnWidth, ui::font_small()),
                 kColumnX, 50, ui::font_small(), kMuted);
        draw_pair(66, "USED", ui::bytes(used_bytes(filesystem)), color);
        draw_pair(81, "FREE", ui::bytes(filesystem.available));
        draw_pair(96, "TOTAL", ui::bytes(filesystem.size));

        ui::text("SHARES", ui::kMargin, 113, ui::font_small(), kMuted);
        ui::text(ui::fit(filesystem_shares(filesystem), ui::kWidth - 58, ui::font_small()),
                 50, 113, ui::font_small(), kAccent);
    }
    static const ui::Hint hints[] = {
        {ui::kKeyUpDown, "Next"}, {"R", "Refresh"}, {ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

void draw_disk() {
    ui::header("DISK", kAccent);
    if (draw_error()) {
        return;
    }
    if (disk_count == 0) {
        ui::message("No disks", "OpenMediaVault reported no physical disks.",
                    ui::color::kWarn);
    } else {
        ui::header_counter(selected_disk, disk_count);
        const omv::DiskStatus& disk = disks[selected_disk];
        const bool known = !disk.temperature.isEmpty() && disk.temperature != "-";
        const float celsius = known ? disk.temperature.toFloat() : 0.0f;
        const uint16_t color = known
            ? ui::temperature_color(celsius, kDiskWarnCelsius, kDiskCriticalCelsius)
            : ui::color::kDim;

        ui::ring(kGaugeX, kGaugeY, kGaugeRadius, 8, known ? celsius / 70.0f : 0.0f, color);
        if (known) {
            ui::temperature(disk.temperature, kGaugeX, kGaugeY - 4, ui::font_body(), kText,
                            ui::Datum::middle_center);
        } else {
            ui::text("N/A", kGaugeX, kGaugeY - 4, ui::font_body(), kText,
                     ui::Datum::middle_center);
        }
        ui::text("TEMP", kGaugeX, kGaugeY + 10, ui::font_small(), kMuted,
                 ui::Datum::middle_center);

        ui::text(ui::fit(disk.model, kColumnWidth, ui::font_body()), kColumnX, 36,
                 ui::font_body(), kText);
        ui::text(ui::fit(short_device(disk.device), kColumnWidth, ui::font_small()),
                 kColumnX, 50, ui::font_small(), kMuted);
        draw_pair(68, "SIZE", ui::bytes(disk.size));
        const char* state = !known ? "Unknown"
            : celsius >= kDiskCriticalCelsius ? "Hot"
            : celsius >= kDiskWarnCelsius ? "Warm"
            : "Normal";
        draw_pair(86, "THERMAL", state, color);
    }
    static const ui::Hint hints[] = {
        {ui::kKeyUpDown, "Next"}, {"R", "Refresh"}, {ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

size_t step(size_t value, size_t count, char key) {
    if (key == ext_key::kUp) {
        return value > 0 ? value - 1 : (count == 0 ? 0 : count - 1);
    }
    if (key == ext_key::kDown) {
        return value + 1 < count ? value + 1 : 0;
    }
    return value;
}

ServiceStatus status() {
    return network_service_status(checked, online);
}

void draw_logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    for (int layer = 0; layer < 3; ++layer) {
        const int top = y + 5 + layer * 19;
        gfx.fillRoundRect(x + 4, top, 56, 16, 5, kAccent);
        gfx.fillRoundRect(x + 12, top + 6, 28, 4, 2,
                          ui::mix(kAccent, ui::color::kBackground, 90));
        gfx.fillCircle(x + 50, top + 8, 3, ui::color::kBackground);
        gfx.fillCircle(x + 50, top + 8, 2, ui::color::kGood);
    }
}

void initialize() {
    refresh_data();
}

void open() {
    view = View::Overview;
    selected_filesystem = 0;
    selected_disk = 0;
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
        case View::Filesystems:
            draw_filesystem();
            break;
        case View::Disks:
            draw_disk();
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
            if (key == 'f') {
                view = View::Filesystems;
                return true;
            }
            if (key == 'd') {
                view = View::Disks;
                return true;
            }
            return false;
        case View::Filesystems:
            if (key == ext_key::kLeft) {
                view = View::Overview;
                return true;
            }
            selected_filesystem = step(selected_filesystem, filesystem_count, key);
            return key == ext_key::kUp || key == ext_key::kDown;
        case View::Disks:
            if (key == ext_key::kLeft) {
                view = View::Overview;
                return true;
            }
            selected_disk = step(selected_disk, disk_count, key);
            return key == ext_key::kUp || key == ext_key::kDown;
    }
    return false;
}

void read_host(String& value) {
    value = String(extension_config::omv_host) + ":" + String(extension_config::omv_port);
}

void read_username(String& value) {
    load_login();
    value = username;
}

void write_username(const String& value) {
    load_login();
    username = value;
    store_login();
}

void read_password(String& value) {
    load_login();
    value = password;
}

void write_password(const String& value) {
    load_login();
    password = value;
    store_login();
}

void write_read_only(const String&) {
}

size_t settings_provider(ExtensionSettingField* fields, size_t capacity) {
    if (capacity < 3) {
        return 0;
    }
    fields[0] = {"OPENMEDIAVAULT", "Host", false, true, read_host, write_read_only};
    fields[1] = {"OPENMEDIAVAULT", "Username", false, false, read_username, write_username};
    fields[2] = {"OPENMEDIAVAULT", "Password", true, false, read_password, write_password};
    return 3;
}

}  // namespace

const ServiceExtension extension = {
    "OPENMEDIAVAULT",
    'm',
    kAccent,
    status,
    draw_logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
};

HOMELAB_REGISTER_EXTENSION(extension, 30)

}  // namespace omv_extension
