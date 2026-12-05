#pragma once

// An AirPlay receiver found on the network (an `_airplay._tcp` service), and whether pyatv would control it through
// the MRP tunnel (protocols/airplay/utils.py, is_remote_control_supported): a HomePod with transient pairing, an
// Apple TV on tvOS 13 or later once paired with its PIN.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace ampify::airplay {

struct Device {
    enum class Kind { HomePod, AppleTv, Other };

    std::string id;    // the TXT "deviceid" (a MAC address), else the service name
    std::string name;  // the service instance name, as the user named the device
    std::string address;
    uint16_t port = 0;
    std::string model;
    std::string osVersion;
    uint64_t features = 0;
    Kind kind = Kind::Other;
};

// "0x1234" or "0x1234,0xABCD" (the upper half after the comma), as pyatv's parse_features.
std::optional<uint64_t> ParseFeatures(std::string_view text);

Device DeviceFromService(std::string_view instance, const std::map<std::string, std::string>& txt);

// HomePods need no pairing; an Apple TV needs its PIN once; anything else is not offered.
bool CanControl(const Device& device);
bool NeedsPin(const Device& device);

// { id, name, kind: "homepod" | "appletv" | "other", model, canControl, needsPin, paired }
std::string DeviceJson(const Device& device, bool paired);

}  // namespace ampify::airplay
