#include "device.hpp"

#include <charconv>

#include "../base/json.hpp"

namespace ampify::airplay {

namespace {

constexpr int kFirstRemoteTvos = 13;

std::optional<uint64_t> ParseHex(std::string_view text) {
    if (text.size() < 3 || text.size() > 10 || text.substr(0, 2) != "0x") return std::nullopt;
    uint64_t value = 0;
    auto [ptr, error] = std::from_chars(text.data() + 2, text.data() + text.size(), value, 16);
    if (error != std::errc{} || ptr != text.data() + text.size()) return std::nullopt;
    return value;
}

std::string Field(const std::map<std::string, std::string>& txt, const char* key) {
    auto found = txt.find(key);
    return found == txt.end() ? std::string{} : found->second;
}

}  // namespace

std::optional<uint64_t> ParseFeatures(std::string_view text) {
    size_t comma = text.find(',');
    std::optional<uint64_t> low = ParseHex(text.substr(0, comma));
    if (!low) return std::nullopt;
    if (comma == std::string_view::npos) return low;
    std::optional<uint64_t> high = ParseHex(text.substr(comma + 1));
    if (!high) return std::nullopt;
    return (*high << 32) | *low;
}

Device DeviceFromService(std::string_view instance, const std::map<std::string, std::string>& txt) {
    Device device;
    device.name = std::string(instance);
    device.id = Field(txt, "deviceid");
    if (device.id.empty()) device.id = device.name;
    device.model = Field(txt, "model");
    device.osVersion = Field(txt, "osvers");
    std::string features = Field(txt, "features");
    if (features.empty()) features = Field(txt, "ft");
    device.features = ParseFeatures(features).value_or(0);
    if (device.model.rfind("AudioAccessory", 0) == 0) device.kind = Device::Kind::HomePod;
    else if (device.model.rfind("AppleTV", 0) == 0) device.kind = Device::Kind::AppleTv;
    return device;
}

bool CanControl(const Device& device) {
    if (device.kind == Device::Kind::HomePod) return true;
    if (device.kind != Device::Kind::AppleTv) return false;
    int major = 0;
    std::from_chars(device.osVersion.data(), device.osVersion.data() + device.osVersion.size(), major);
    return major >= kFirstRemoteTvos;
}

bool NeedsPin(const Device& device) { return device.kind == Device::Kind::AppleTv; }

std::string DeviceJson(const Device& device, bool paired) {
    Json out(Json::Object{});
    out.Set("id", Json(device.id));
    out.Set("name", Json(device.name));
    out.Set("kind", Json(device.kind == Device::Kind::HomePod  ? "homepod"
                         : device.kind == Device::Kind::AppleTv ? "appletv"
                                                                 : "other"));
    out.Set("model", Json(device.model));
    out.Set("canControl", Json(CanControl(device)));
    out.Set("needsPin", Json(NeedsPin(device)));
    out.Set("paired", Json(paired));
    return out.Dump();
}

}  // namespace ampify::airplay
