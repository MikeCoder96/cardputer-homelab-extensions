#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <stdlib.h>

#include "extensions/extension_config.h"
#include "extensions/opnsense/opnsense_client.h"

namespace opnsense {
namespace {

uint64_t parse_uint64(JsonVariant value) {
    const String text = value.as<String>();
    return strtoull(text.c_str(), nullptr, 10);
}

String first_ipv4(JsonObject row) {
    JsonArray addresses = row["ipv4"].as<JsonArray>();
    if (addresses.isNull() || addresses.size() == 0) {
        return "-";
    }

    String address = addresses[0]["ipaddr"] | "-";
    const int prefix_separator = address.indexOf('/');
    if (prefix_separator >= 0) {
        address = address.substring(0, prefix_separator);
    }
    return address;
}

// One kept-alive TLS connection serves every request of a refresh; a
// handshake costs far more than a request on the ESP32.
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
    url += extension_config::opnsense_host;
    url += ":";
    url += extension_config::opnsense_port;
    return url;
}

bool Client::request(const String& path, JsonDocument& response) {
    last_error_ = "";

    if (WiFi.status() != WL_CONNECTED) {
        last_error_ = "WiFi disconnected";
        return false;
    }
    if (extension_config::opnsense_host[0] == '\0' ||
        extension_config::opnsense_api_key[0] == '\0' ||
        extension_config::opnsense_api_secret[0] == '\0') {
        last_error_ = "OPNsense config missing";
        return false;
    }

    if (!http.connected()) {
        if (extension_config::opnsense_tls_insecure) {
            // Local OPNsense installations commonly use a self-signed certificate.
            tls_client.setInsecure();
        } else {
            if (extension_config::opnsense_ca_cert[0] == '\0') {
                last_error_ = "OPNsense CA missing";
                return false;
            }
            tls_client.setCACert(extension_config::opnsense_ca_cert);
        }
    }

    http.setReuse(true);
    if (!http.begin(tls_client, base_url() + path)) {
        last_error_ = "HTTP init failed";
        return false;
    }

    http.setAuthorization(
        extension_config::opnsense_api_key,
        extension_config::opnsense_api_secret
    );
    const int response_code = http.GET();
    const String payload = http.getString();
    if (response_code < 200 || response_code >= 300) {
        last_error_ = "GET ";
        last_error_ += path;
        last_error_ += " HTTP ";
        last_error_ += response_code;

        String detail = payload;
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

    const DeserializationError error = deserializeJson(response, payload);
    http.end();
    if (error) {
        last_error_ = "Invalid OPNsense JSON";
        return false;
    }
    return true;
}

bool Client::refresh(
    SystemStatus& system,
    InterfaceStatus* interfaces,
    size_t interface_capacity,
    size_t& interface_count,
    GatewayStatus* gateways,
    size_t gateway_capacity,
    size_t& gateway_count,
    FirewallCounter* firewall_counters,
    size_t firewall_capacity,
    size_t& firewall_count
) {
    const ConnectionScope connection;
    interface_count = 0;
    gateway_count = 0;
    firewall_count = 0;

    JsonDocument resources_response;
    if (!request("/api/diagnostics/system/system_resources", resources_response)) {
        return false;
    }
    JsonObject memory = resources_response["memory"].as<JsonObject>();
    if (memory.isNull()) {
        last_error_ = "OPNsense memory data missing";
        return false;
    }
    system.memory_used = parse_uint64(memory["used"]);
    system.memory_total = parse_uint64(memory["total"]);

    JsonDocument time_response;
    if (!request("/api/diagnostics/system/system_time", time_response)) {
        return false;
    }
    system.uptime = time_response["uptime"] | "-";
    system.load_average = time_response["loadavg"] | "-";
    system.cpu_temperature = "-";

    JsonDocument temperature_response;
    if (request(
            "/api/diagnostics/system/system_temperature",
            temperature_response)) {
        JsonArray temperature_rows = temperature_response.as<JsonArray>();
        for (JsonObject row : temperature_rows) {
            const String type = row["type"] | "";
            if (type == "cpu") {
                system.cpu_temperature = row["temperature"] | "-";
                break;
            }
        }
    }

    JsonDocument interfaces_response;
    if (!request(
            "/api/interfaces/overview/interfaces_info?details=1",
            interfaces_response)) {
        return false;
    }
    JsonArray interface_rows = interfaces_response["rows"].as<JsonArray>();
    if (interface_rows.isNull()) {
        last_error_ = "OPNsense interface data missing";
        return false;
    }
    for (JsonObject row : interface_rows) {
        const String identifier = row["identifier"] | "";
        if (identifier.isEmpty() || interface_count >= interface_capacity) {
            continue;
        }
        InterfaceStatus& interface_status = interfaces[interface_count++];
        interface_status.identifier = identifier;
        interface_status.device = row["device"] | "-";
        interface_status.description = row["description"] | identifier;
        interface_status.status = row["status"] | "unknown";
        interface_status.address = first_ipv4(row);
    }

    JsonDocument gateways_response;
    if (!request(
            "/api/routing/settings/search_gateway",
            gateways_response)) {
        return false;
    }
    JsonArray gateway_rows = gateways_response["rows"].as<JsonArray>();
    if (gateway_rows.isNull()) {
        last_error_ = "OPNsense gateway data missing";
        return false;
    }
    for (JsonObject row : gateway_rows) {
        if (gateway_count >= gateway_capacity) {
            break;
        }
        GatewayStatus& gateway = gateways[gateway_count++];
        gateway.name = row["name"] | "-";
        gateway.description = row["descr"] | "";
        gateway.interface_name = row["interface"] | "-";
        gateway.status = row["status"] | "unknown";
        gateway.delay = row["delay"] | "-";
        gateway.loss = row["loss"] | "-";
        gateway.default_gateway = row["defaultgw"] | false;
    }

    JsonDocument firewall_response;
    if (!request("/api/diagnostics/firewall/stats", firewall_response)) {
        return false;
    }
    JsonArray firewall_rows = firewall_response.as<JsonArray>();
    if (firewall_rows.isNull()) {
        last_error_ = "OPNsense firewall data missing";
        return false;
    }
    for (JsonObject row : firewall_rows) {
        if (firewall_count >= firewall_capacity) {
            break;
        }
        FirewallCounter& counter = firewall_counters[firewall_count++];
        counter.label = row["label"] | "-";
        counter.value = row["value"] | static_cast<uint64_t>(0);
    }

    return true;
}

}  // namespace opnsense
