#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "extensions/extension_config.h"
#include "extensions/proxmox/proxmox_client.h"

namespace proxmox {
namespace {

const char* guest_kind_path(GuestKind kind) {
    return kind == GuestKind::Lxc ? "lxc" : "qemu";
}

const char* guest_action_path(GuestAction action) {
    switch (action) {
        case GuestAction::Start:
            return "start";
        case GuestAction::Shutdown:
            return "shutdown";
        case GuestAction::Stop:
            return "stop";
        case GuestAction::Reset:
            return "reset";
    }
    return "";
}

const char* node_action_command(NodeAction action) {
    return action == NodeAction::Reboot ? "reboot" : "shutdown";
}

// One kept-alive TLS connection serves every request of a refresh or action;
// a handshake costs far more than a request on the ESP32.
WiFiClientSecure tls_client;
HTTPClient http;

// Closes the shared connection when a batch of requests ends.
struct ConnectionScope {
    ~ConnectionScope() {
        tls_client.stop();
    }
};

}  // namespace

String Client::base_url() const {
    String url = "https://";
    url += extension_config::proxmox_host;
    url += ":";
    url += extension_config::proxmox_port;
    url += "/api2/json";
    return url;
}

bool Client::request(
    const char* method,
    const String& path,
    const String& body,
    JsonDocument* response
) {
    last_error_ = "";

    if (WiFi.status() != WL_CONNECTED) {
        last_error_ = "WiFi disconnected";
        return false;
    }
    if (extension_config::proxmox_host[0] == '\0' ||
        extension_config::proxmox_token_id[0] == '\0' ||
        extension_config::proxmox_token_secret[0] == '\0') {
        last_error_ = "Proxmox config missing";
        return false;
    }

    if (!http.connected()) {
        if (extension_config::proxmox_tls_insecure) {
            // Proxmox commonly uses a self-signed local certificate.
            tls_client.setInsecure();
        } else {
            if (extension_config::proxmox_ca_cert[0] == '\0') {
                last_error_ = "Proxmox CA missing";
                return false;
            }
            tls_client.setCACert(extension_config::proxmox_ca_cert);
        }
    }

    http.setReuse(true);
    if (!http.begin(tls_client, base_url() + path)) {
        last_error_ = "HTTP init failed";
        return false;
    }

    String authorization = "PVEAPIToken=";
    authorization += extension_config::proxmox_token_id;
    authorization += "=";
    authorization += extension_config::proxmox_token_secret;
    http.addHeader("Authorization", authorization);

    int response_code = 0;
    if (strcmp(method, "GET") == 0) {
        response_code = http.GET();
    } else {
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        response_code = http.POST(body);
    }

    const String payload = http.getString();
    if (response_code < 200 || response_code >= 300) {
        last_error_ = method;
        last_error_ += " ";
        last_error_ += path;
        last_error_ += " HTTP ";
        last_error_ += response_code;

        String detail;
        JsonDocument error_document;
        if (!deserializeJson(error_document, payload)) {
            JsonVariant errors = error_document["errors"];
            if (!errors.isNull()) {
                serializeJson(errors, detail);
            }
        }
        if (detail.isEmpty()) {
            detail = payload;
        }
        detail.replace('\n', ' ');
        if (detail.length() > 100) {
            detail = detail.substring(0, 100);
        }
        if (!detail.isEmpty()) {
            last_error_ += " ";
            last_error_ += detail;
        }
        http.end();
        return false;
    }

    if (response != nullptr) {
        const DeserializationError error = deserializeJson(*response, payload);
        if (error) {
            last_error_ = "Invalid Proxmox JSON";
            http.end();
            return false;
        }
    }

    http.end();
    return true;
}

bool Client::refresh(
    NodeStatus& node,
    GuestStatus* guests,
    size_t guest_capacity,
    size_t& guest_count
) {
    const ConnectionScope connection;
    guest_count = 0;

    JsonDocument nodes_response;
    if (!request("GET", "/nodes", "", &nodes_response)) {
        return false;
    }

    JsonArray nodes = nodes_response["data"].as<JsonArray>();
    if (nodes.isNull() || nodes.size() == 0) {
        last_error_ = "No Proxmox nodes";
        return false;
    }

    JsonObject selected_node;
    for (JsonObject candidate : nodes) {
        if (candidate["status"] == "online") {
            selected_node = candidate;
            break;
        }
    }
    if (selected_node.isNull()) {
        selected_node = nodes[0].as<JsonObject>();
    }

    node.name = selected_node["node"] | "";
    node.status = selected_node["status"] | "unknown";
    if (node.name.isEmpty()) {
        last_error_ = "Proxmox node name missing";
        return false;
    }

    JsonDocument node_response;
    if (!request("GET", "/nodes/" + node.name + "/status", "", &node_response)) {
        return false;
    }

    JsonObject node_data = node_response["data"].as<JsonObject>();
    node.cpu = node_data["cpu"] | 0.0f;
    node.uptime = node_data["uptime"] | static_cast<uint64_t>(0);
    node.memory_used = node_data["memory"]["used"] | static_cast<uint64_t>(0);
    node.memory_total = node_data["memory"]["total"] | static_cast<uint64_t>(0);

    JsonDocument resources_response;
    if (!request("GET", "/cluster/resources?type=vm", "", &resources_response)) {
        return false;
    }

    JsonArray resources = resources_response["data"].as<JsonArray>();
    if (resources.isNull()) {
        last_error_ = "Proxmox resources missing";
        return false;
    }

    for (JsonObject resource : resources) {
        const char* type = resource["type"] | "";
        if (strcmp(type, "qemu") != 0 && strcmp(type, "lxc") != 0) {
            continue;
        }
        if (guest_count >= guest_capacity) {
            break;
        }

        GuestStatus& guest = guests[guest_count++];
        guest.kind = strcmp(type, "lxc") == 0 ? GuestKind::Lxc : GuestKind::Qemu;
        guest.node = resource["node"] | "";
        guest.name = resource["name"] | "(unnamed)";
        guest.status = resource["status"] | "unknown";
        guest.vmid = resource["vmid"] | 0U;
        guest.cpu = resource["cpu"] | 0.0f;
        guest.max_cpu = resource["maxcpu"] | 0U;
        guest.memory_used = resource["mem"] | static_cast<uint64_t>(0);
        guest.memory_total = resource["maxmem"] | static_cast<uint64_t>(0);
        guest.disk_used = resource["disk"] | static_cast<uint64_t>(0);
        guest.disk_total = resource["maxdisk"] | static_cast<uint64_t>(0);
        guest.uptime = resource["uptime"] | static_cast<uint64_t>(0);
    }

    return true;
}

bool Client::perform_guest_action(
    const GuestStatus& guest,
    GuestAction action
) {
    const ConnectionScope connection;
    String path = "/nodes/";
    path += guest.node;
    path += "/";
    path += guest_kind_path(guest.kind);
    path += "/";
    path += guest.vmid;
    path += "/status/";
    path += guest_action_path(action);
    return request("POST", path, "", nullptr);
}

bool Client::perform_node_action(
    const NodeStatus& node,
    NodeAction action
) {
    const ConnectionScope connection;
    String path = "/nodes/";
    path += node.name;
    path += "/status";
    String body = "command=";
    body += node_action_command(action);
    return request("POST", path, body, nullptr);
}

}  // namespace proxmox
