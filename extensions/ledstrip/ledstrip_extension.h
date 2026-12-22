#pragma once

#include "extensions/framework/service_extension.h"

// HappyLighting / Triones BLE LED strip, controlled through the ledstrip HTTP
// bridge (HappyLabningh/ledstrip, Proxmox CT "ledstrip", port 8780).
namespace ledstrip_extension {

extern const ServiceExtension extension;

}  // namespace ledstrip_extension
