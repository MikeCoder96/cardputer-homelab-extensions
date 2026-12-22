#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

namespace omv {

struct FilesystemStatus {
    String device;
    String label;
    String type;
    String mountpoint;
    String used;
    uint64_t available = 0;
    uint64_t size = 0;
    int percentage = -1;
};

struct ShareStatus {
    String name;
    String device;
    String absolute_path;
    String status;
};

struct DiskStatus {
    String device;
    String model;
    uint64_t size = 0;
    String temperature;
};

class Client {
public:
    bool refresh(
        const String& username,
        const String& password,
        FilesystemStatus* filesystems,
        size_t filesystem_capacity,
        size_t& filesystem_count,
        ShareStatus* shares,
        size_t share_capacity,
        size_t& share_count,
        DiskStatus* disks,
        size_t disk_capacity,
        size_t& disk_count
    );

    const String& last_error() const { return last_error_; }

private:
    bool login(const String& username, const String& password);
    bool call(
        const char* service,
        const char* method,
        const String& params_json,
        JsonDocument& response
    );
    bool send_payload(
        const String& payload,
        JsonDocument& response,
        bool capture_cookie
    );
    String base_url() const;
    String cookie_;
    String last_error_;
};

}  // namespace omv
