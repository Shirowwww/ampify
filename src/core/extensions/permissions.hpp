#pragma once

// The permissions a manifest may ask for (docs/extensions/api.md). schemas/manifest.schema.json lists the
// same names, and schemas/catalog.schema.json all but the firstPartyOnly ones: tests/extensions/manifest_tests.cpp reads both
// and compares them to this table.

#include <string>
#include <string_view>
#include <vector>

#include "../base/settings_keys.hpp"

namespace ampify {

class Settings;

struct PermissionInfo {
    std::string_view name;
    std::string_view serviceSetting;  // the kit service it needs on, such as discord.enabled; empty for none
    bool reserved;                    // accepted, but no function uses it yet
    bool firstPartyOnly;              // only an element of kKitElements may hold it, never a download
};

// In the order of their names.
inline constexpr PermissionInfo kPermissions[] = {
    {"airplay.control", "", false, false},
    {"audio.analyze", "", false, false},  {"audio.eq", "", false, false},
    {"audio.gain", "", false, false},     {"audio.mix", "", false, false},
    {"audio.sing", "", false, false},
    {"clipboard.read", "", false, false},
    {"clipboard.write", "", false, false}, {"fs.open", "", false, false}, {"fs.output", "", false, false},
    {"ipc.discord", kDiscordKey, false, false},
    {"kit.manage", "", false, true},      {"library.read", "", false, false},
    {"library.write", "", false, false},   {"midi.input", kMidiKey, false, false},
    {"notifications", "", false, false},  {"player.control", "", false, false},
    {"player.read", "", false, false},    {"services.read", "", true, false},
    {"spotify.control", "", false, false}, {"storage", "", false, false},
    {"ui.fullscreen", "", false, false},
    {"ui.keyboard", "", false, false},    {"ui.menu", "", false, false},
    {"ui.page", "", false, false},        {"ui.panel", "", false, false},
    {"ui.playbar", "", false, false},     {"ui.popup", "", false, false},
    {"ui.sidebar", "", false, false},     {"ui.topbar", "", false, false},
    {"ui.tray", kTrayKey, false, false},
    {"ui.window", "", false, false},
};

// network:<host> grants requests to one host, written in lowercase.
inline constexpr std::string_view kNetworkPermissionPrefix = "network:";

// The row of a fixed permission, or null (a network:<host> permission has none).
const PermissionInfo* FindPermission(std::string_view name);

// A host name in lowercase: letters, digits, dots and hyphens only.
bool IsHostName(std::string_view host);

// A name of kPermissions, or network:<host> with a lowercase host name.
bool IsKnownPermission(std::string_view permission);

// The user switched an element on, their consent to the services its permissions need: they are turned on with it.
// An element cannot turn one on by itself, and remote control has no permission: it is the user's alone.
void SwitchOnServices(Settings& settings, const std::vector<std::string>& permissions);

}  // namespace ampify
