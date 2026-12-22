#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

namespace opnsense {

struct SystemStatus {
    uint64_t memory_used = 0;
    uint64_t memory_total = 0;
    String uptime;
    String load_average;
    String cpu_temperature;
};

struct InterfaceStatus {
    String identifier;
    String device;
    String description;
    String status;
    String address;
};

struct GatewayStatus {
    String name;
    String description;
    String interface_name;
    String status;
    String delay;
    String loss;
    bool default_gateway = false;
};

struct FirewallCounter {
    String label;
    uint64_t value = 0;
};

class Client {
public:
    bool refresh(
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
    );

    const String& last_error() const { return last_error_; }

private:
    bool request(const String& path, JsonDocument& response);
    String base_url() const;
    String last_error_;
};

}  // namespace opnsense
