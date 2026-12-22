#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>


namespace proxmox {

enum class GuestKind : uint8_t {
    Qemu,
    Lxc,
};

enum class GuestAction : uint8_t {
    Start,
    Shutdown,
    Stop,
    Reset,
};

enum class NodeAction : uint8_t {
    Reboot,
    Shutdown,
};

struct NodeStatus {
    String name;
    String status;
    float cpu = 0.0f;
    uint64_t memory_used = 0;
    uint64_t memory_total = 0;
    uint64_t uptime = 0;
};

struct GuestStatus {
    GuestKind kind = GuestKind::Qemu;
    String node;
    String name;
    String status;
    uint32_t vmid = 0;
    float cpu = 0.0f;
    uint32_t max_cpu = 0;
    uint64_t memory_used = 0;
    uint64_t memory_total = 0;
    uint64_t disk_used = 0;
    uint64_t disk_total = 0;
    uint64_t uptime = 0;
};

class Client {
public:
    bool refresh(
        NodeStatus& node,
        GuestStatus* guests,
        size_t guest_capacity,
        size_t& guest_count
    );

    bool perform_guest_action(
        const GuestStatus& guest,
        GuestAction action
    );

    bool perform_node_action(
        const NodeStatus& node,
        NodeAction action
    );

    const String& last_error() const { return last_error_; }

private:
    bool request(
        const char* method,
        const String& path,
        const String& body,
        JsonDocument* response
    );

    String base_url() const;
    String last_error_;
};

}  // namespace proxmox
