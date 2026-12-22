#pragma once

#include "extensions/framework/service_extension.h"

// LabFanControl: ESP32 PWM fan controller driven by UPS power from NUT
// (LabFanControl/, HTTP API on port 80, mDNS name lanfan.local).
namespace labfan_extension {

extern const ServiceExtension extension;

}  // namespace labfan_extension
