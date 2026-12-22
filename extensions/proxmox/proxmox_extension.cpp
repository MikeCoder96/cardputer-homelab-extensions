#include "extensions/proxmox/proxmox_extension.h"
#include "extensions/framework/extension_registry.h"

#include "app/host.h"
#include "extensions/extension_config.h"
#include "extensions/assets/logo_assets.h"
#include "extensions/proxmox/proxmox_client.h"
#include "ui/ui.h"

namespace proxmox_extension {
namespace {

using ui::color::kBad;
using ui::color::kMuted;
using ui::color::kText;
using ui::color::kWarn;

constexpr uint16_t kAccent = ui::rgb(229, 112, 0);
constexpr size_t kVisibleRows = 5;
constexpr int kRowHeight = 18;

enum class View : uint8_t {
    Overview,
    Guests,
    Guest,
    Node,
};

proxmox::Client client;
proxmox::NodeStatus node;
proxmox::GuestStatus guests[32];
size_t guest_count = 0;
size_t selected = 0;
View view = View::Overview;
bool checked = false;
bool online = false;
String error;
String notice;
bool notice_ok = true;
proxmox::GuestAction pending_guest_action = proxmox::GuestAction::Start;
proxmox::NodeAction pending_node_action = proxmox::NodeAction::Reboot;

bool is_container(const proxmox::GuestStatus& guest) {
    return guest.kind == proxmox::GuestKind::Lxc;
}

String guest_title(const proxmox::GuestStatus& guest) {
    return String(is_container(guest) ? "CT " : "VM ") + String(guest.vmid);
}

String upper(const String& value) {
    String result = value;
    result.toUpperCase();
    return result;
}

const char* guest_action_name(proxmox::GuestAction action) {
    switch (action) {
        case proxmox::GuestAction::Start:
            return "Start";
        case proxmox::GuestAction::Shutdown:
            return "Shutdown";
        case proxmox::GuestAction::Stop:
            return "Stop";
        case proxmox::GuestAction::Reset:
            return "Reset";
    }
    return "";
}

const char* guest_action_detail(proxmox::GuestAction action) {
    switch (action) {
        case proxmox::GuestAction::Start:
            return "Boots the guest.";
        case proxmox::GuestAction::Shutdown:
            return "Sends a clean shutdown request.";
        case proxmox::GuestAction::Stop:
            return "Hard stop. Unsaved data may be lost.";
        case proxmox::GuestAction::Reset:
            return "Hard reset. Unsaved data may be lost.";
    }
    return "";
}

const char* node_action_name(proxmox::NodeAction action) {
    return action == proxmox::NodeAction::Reboot ? "Reboot" : "Shutdown";
}

void refresh_data() {
    online = client.refresh(
        node, guests, sizeof(guests) / sizeof(guests[0]), guest_count);
    checked = true;
    error = online ? "" : client.last_error();
    if (selected >= guest_count) {
        selected = guest_count == 0 ? 0 : guest_count - 1;
    }
}

void reload() {
    ui::loading("PROXMOX", kAccent, "Loading node and guests...");
    refresh_data();
}

void draw_error() {
    ui::header_pill("ERROR", kBad);
    ui::message("Request failed", error, kBad);
    static const ui::Hint hints[] = {{"R", "Retry"}, {"ESC", "Home"}};
    ui::footer(hints);
}

void draw_node_summary(int y) {
    ui::text(ui::fit(node.name, 150, ui::font_body()), ui::kMargin, y,
             ui::font_body(), kText);
    ui::text("UP " + ui::duration(node.uptime), ui::kWidth - ui::kMargin, y,
             ui::font_small(), kMuted, ui::Datum::middle_right);
}

void draw_node_metrics(int cpu_y, int ram_y) {
    ui::metric(cpu_y, "CPU", node.cpu, ui::percent(node.cpu),
               ui::level_color(node.cpu));
    const float memory = ui::ratio(node.memory_used, node.memory_total);
    ui::metric(ram_y, "RAM", memory,
               ui::bytes(node.memory_used) + " / " + ui::bytes(node.memory_total),
               ui::level_color(memory));
}

void draw_overview() {
    ui::header("PROXMOX", kAccent);
    if (!error.isEmpty()) {
        draw_error();
        return;
    }
    ui::header_pill(upper(node.status).c_str(), ui::state_color(node.status));

    size_t vm_total = 0;
    size_t vm_running = 0;
    size_t ct_total = 0;
    size_t ct_running = 0;
    for (size_t index = 0; index < guest_count; ++index) {
        const bool running = guests[index].status == "running";
        if (is_container(guests[index])) {
            ++ct_total;
            ct_running += running ? 1 : 0;
        } else {
            ++vm_total;
            vm_running += running ? 1 : 0;
        }
    }

    draw_node_summary(37);
    draw_node_metrics(55, 69);
    ui::tile(ui::kMargin, 80, 108, 36, "VMS RUNNING",
             String(vm_running) + " / " + String(vm_total), ui::color::kInfo);
    ui::tile(124, 80, 108, 36, "CONTAINERS UP",
             String(ct_running) + " / " + String(ct_total), ui::color::kGood);

    static const ui::Hint hints[] = {
        {"S", "Guests"}, {"N", "Node"}, {"R", "Refresh"}, {"ESC", "Home"}};
    ui::footer(hints);
}

void draw_guest_row(const proxmox::GuestStatus& guest, int y, bool highlighted) {
    if (highlighted) {
        ui::row_highlight(y, kRowHeight, kAccent);
    }
    const int cy = y + kRowHeight / 2;
    const uint16_t kind_color = is_container(guest) ? ui::color::kGood : ui::color::kInfo;
    lgfx::LovyanGFX& gfx = ui::gfx();
    gfx.fillRoundRect(12, cy - 5, 18, 11, 3,
                      ui::mix(kind_color, ui::color::kBackground, 70));
    ui::text(is_container(guest) ? "CT" : "VM", 21, cy, ui::font_small(),
             kind_color, ui::Datum::middle_center);
    ui::text(String(guest.vmid), 36, cy, ui::font_small(), kMuted);
    ui::text(ui::fit(guest.name, 108, ui::font_body()), 62, cy,
             ui::font_body(), kText);
    const uint16_t state = ui::state_color(guest.status);
    ui::text(guest.status, 220, cy, ui::font_small(), kMuted,
             ui::Datum::middle_right);
    gfx.fillCircle(226, cy, 2, state);
}

void draw_guests() {
    ui::header("GUESTS", kAccent);
    if (!error.isEmpty()) {
        draw_error();
        return;
    }
    if (guest_count == 0) {
        ui::message("No guests", "Grant VM.Audit on /vms to list VMs and containers.",
                    kWarn);
    } else {
        ui::header_counter(selected, guest_count);
        const size_t first = ui::window_start(selected, kVisibleRows, guest_count);
        const size_t last = min(guest_count, first + kVisibleRows);
        for (size_t index = first; index < last; ++index) {
            draw_guest_row(guests[index],
                           ui::kContentTop + static_cast<int>(index - first) * kRowHeight,
                           index == selected);
        }
        ui::scrollbar(ui::kContentTop, kRowHeight * kVisibleRows, first,
                      kVisibleRows, guest_count);
    }
    static const ui::Hint hints[] = {
        {ui::kKeyUpDown, "Select"}, {ui::kKeyEnter, "Open"},
        {"R", "Refresh"}, {ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

void draw_notice_or(int y, const String& info) {
    if (!notice.isEmpty()) {
        ui::banner(y, notice, notice_ok ? ui::color::kGood : kBad);
        return;
    }
    ui::text(info, ui::kMargin, y + 7, ui::font_small(), kMuted);
}

void draw_guest() {
    const proxmox::GuestStatus& guest = guests[selected];
    ui::header(guest_title(guest).c_str(), kAccent);
    ui::header_pill(upper(guest.status).c_str(), ui::state_color(guest.status));

    ui::text(ui::fit(guest.name, 150, ui::font_body()), ui::kMargin, 37,
             ui::font_body(), kText);
    ui::text("on " + guest.node, ui::kWidth - ui::kMargin, 37, ui::font_small(),
             kMuted, ui::Datum::middle_right);

    const float memory = ui::ratio(guest.memory_used, guest.memory_total);
    const float disk = ui::ratio(guest.disk_used, guest.disk_total);
    ui::metric(52, "CPU", guest.cpu, ui::percent(guest.cpu), ui::level_color(guest.cpu));
    ui::metric(64, "RAM", memory,
               ui::bytes(guest.memory_used) + " / " + ui::bytes(guest.memory_total),
               ui::level_color(memory));
    ui::metric(76, "DISK", disk,
               (guest.disk_used == 0 ? String("-") : ui::bytes(guest.disk_used)) +
                   " / " + ui::bytes(guest.disk_total),
               ui::level_color(disk));

    String info = String(guest.max_cpu) + " vCPU";
    if (guest.uptime > 0) {
        info += "   up " + ui::duration(guest.uptime);
    }
    draw_notice_or(83, info);

    constexpr int kButtonWidth = 53;
    constexpr int kGap = 4;
    ui::button(ui::kMargin, 99, kButtonWidth, 19, "S", "Start", ui::color::kGood);
    ui::button(ui::kMargin + (kButtonWidth + kGap), 99, kButtonWidth, 19, "H", "Shut", kWarn);
    ui::button(ui::kMargin + (kButtonWidth + kGap) * 2, 99, kButtonWidth, 19, "X", "Stop", kBad);
    ui::button(ui::kMargin + (kButtonWidth + kGap) * 3, 99, kButtonWidth, 19, "R", "Reset", kAccent);

    static const ui::Hint hints[] = {{ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

void draw_node() {
    ui::header("NODE", kAccent);
    ui::header_pill(upper(node.status).c_str(), ui::state_color(node.status));
    draw_node_summary(37);
    draw_node_metrics(55, 69);

    size_t running = 0;
    for (size_t index = 0; index < guest_count; ++index) {
        running += guests[index].status == "running" ? 1 : 0;
    }
    draw_notice_or(79, String(guest_count) + " guests, " + String(running) + " running");

    ui::button(ui::kMargin, 98, 108, 20, "R", "Reboot", kWarn);
    ui::button(124, 98, 108, 20, "S", "Shutdown", kBad);
    static const ui::Hint hints[] = {{ui::kKeyBack, "Back"}};
    ui::footer(hints);
}

void run_guest_action() {
    const proxmox::GuestStatus& guest = guests[selected];
    ui::loading("PROXMOX", kAccent,
                String("Sending ") + guest_action_name(pending_guest_action) +
                    " to " + guest_title(guest) + "...");
    notice_ok = client.perform_guest_action(guest, pending_guest_action);
    notice = notice_ok
        ? String(guest_action_name(pending_guest_action)) + " requested"
        : client.last_error();
    refresh_data();
}

void run_node_action() {
    ui::loading("PROXMOX", kAccent,
                String("Sending ") + node_action_name(pending_node_action) + "...");
    notice_ok = client.perform_node_action(node, pending_node_action);
    notice = notice_ok
        ? String(node_action_name(pending_node_action)) + " requested"
        : client.last_error();
}

void confirm_guest_action(proxmox::GuestAction action) {
    pending_guest_action = action;
    const proxmox::GuestStatus& guest = guests[selected];
    host::confirm({
        guest_action_name(action),
        guest_title(guest) + "  " + guest.name,
        guest_action_detail(action),
        guest_action_name(action),
        run_guest_action,
    });
}

void confirm_node_action(proxmox::NodeAction action) {
    pending_node_action = action;
    host::confirm({
        node_action_name(action),
        "Node " + node.name,
        "Every guest on this node will stop.",
        node_action_name(action),
        run_node_action,
    });
}

void open_node() {
    notice = "";
    view = View::Node;
}

bool handle_overview_key(char key) {
    switch (key) {
        case 's':
        case ext_key::kRight:
        case ext_key::kEnter:
            view = View::Guests;
            return true;
        case 'n':
            open_node();
            return true;
        case 'r':
            reload();
            return true;
    }
    return false;
}

bool handle_guests_key(char key) {
    switch (key) {
        case ext_key::kUp:
            selected = selected > 0 ? selected - 1 : selected;
            return true;
        case ext_key::kDown:
            selected = selected + 1 < guest_count ? selected + 1 : selected;
            return true;
        case ext_key::kRight:
        case ext_key::kEnter:
            if (guest_count > 0 && error.isEmpty()) {
                notice = "";
                view = View::Guest;
            }
            return true;
        case 'n':
            open_node();
            return true;
        case 'r':
            reload();
            return true;
        case ext_key::kLeft:
            view = View::Overview;
            return true;
    }
    return false;
}

bool handle_guest_key(char key) {
    switch (key) {
        case 's':
            confirm_guest_action(proxmox::GuestAction::Start);
            return true;
        case 'h':
            confirm_guest_action(proxmox::GuestAction::Shutdown);
            return true;
        case 'x':
            confirm_guest_action(proxmox::GuestAction::Stop);
            return true;
        case 'r':
            confirm_guest_action(proxmox::GuestAction::Reset);
            return true;
        case ext_key::kLeft:
            view = View::Guests;
            return true;
    }
    return false;
}

bool handle_node_key(char key) {
    switch (key) {
        case 'r':
            confirm_node_action(proxmox::NodeAction::Reboot);
            return true;
        case 's':
            confirm_node_action(proxmox::NodeAction::Shutdown);
            return true;
        case ext_key::kLeft:
            view = View::Overview;
            return true;
    }
    return false;
}

ServiceStatus status() {
    return network_service_status(checked, online);
}

void draw_logo(lgfx::LovyanGFX& gfx, int32_t x, int32_t y) {
    ui::bitmap(gfx, x, y, kServiceLogoSize, kServiceLogoSize, kProxmoxLogo);
}

void initialize() {
    refresh_data();
}

void open() {
    view = View::Overview;
    selected = 0;
    notice = "";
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
        case View::Guests:
            draw_guests();
            break;
        case View::Guest:
            draw_guest();
            break;
        case View::Node:
            draw_node();
            break;
    }
    ui::present();
}

bool handle_key(char key) {
    switch (view) {
        case View::Overview:
            return handle_overview_key(key);
        case View::Guests:
            return handle_guests_key(key);
        case View::Guest:
            return handle_guest_key(key);
        case View::Node:
            return handle_node_key(key);
    }
    return false;
}

void read_host(String& value) {
    value = String(extension_config::proxmox_host) + ":" + String(extension_config::proxmox_port);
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
    fields[0] = {"PROXMOX", "Host", false, true, read_host, write_read_only};
    fields[1] = {"PROXMOX", "API token", false, true, read_auth_source, write_read_only};
    return 2;
}

}  // namespace

const ServiceExtension extension = {
    "PROXMOX",
    'p',
    kAccent,
    status,
    draw_logo,
    initialize,
    open,
    draw,
    handle_key,
    settings_provider,
};

HOMELAB_REGISTER_EXTENSION(extension, 10)

}  // namespace proxmox_extension
