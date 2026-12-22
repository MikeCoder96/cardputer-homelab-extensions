#pragma once

#include "extensions/framework/service_extension.h"

// Maintenance shutdown of the homelab (Proxmox, OPNsense, the Raspberry Pi), driven through the
// NUT dashboard / homelab-maint running on the Pi (LabFanControl/homelab-maint, HTTP API
// /api/maintenance on port 80).
namespace maintenance_extension {

extern const ServiceExtension extension;

}  // namespace maintenance_extension
