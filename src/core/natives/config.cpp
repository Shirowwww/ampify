// Natives of the module config (src/core/prelude/config.cpp). An element reads and writes only its own keys, under
// "extensions.<id>." or "apps.<id>.", and never its activation key.

#include <algorithm>
#include <cctype>
#include <charconv>

#include "../api/bridge.hpp"
#include "../api/module.hpp"

namespace ampify::natives {

namespace {

// Keys look like `theme.scheme`: letters, digits, '.', '-' and '_', starting with a letter or a digit.
bool ValidConfigKey(const std::string& key) {
    if (key.empty() || key.size() > 64 || key == kEnabledKey) return false;
    if (key.find("..") != std::string::npos) return false;
    if (!std::isalnum(static_cast<unsigned char>(key[0]))) return false;
    return std::all_of(key.begin(), key.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_';
    });
}

struct ConfigNatives : ScriptBridge {
    // Undefined too for a declared setting whose stored value its manifest no longer takes (a choice an update removed, a
    // number past its bounds): the element then reads the default, which is what the settings page shows.
    AMPIFY_NATIVE(ConfigGet) {
        ScriptExtension* ext = Owner(ctx);
        std::string key = String(ctx, argc, argv, 0).value_or("");
        if (!ValidConfigKey(key)) return Throw(ctx, "TypeError", "invalid setting key: " + key);
        std::optional<std::string> value = HostOf(ext).ReadSetting(ext->manifest().Ref().SettingsPrefix() + key);
        const SettingSpec* spec = ext->manifest().Setting(key);
        if (value && spec && !SettingProblem(*spec, *value).empty()) return JS_UNDEFINED;
        if (value && spec && spec->type == SettingSpec::Type::Shortcut) value = SettingValue(*spec, value);
        return value ? JS_NewStringLen(ctx, value->data(), value->size()) : JS_UNDEFINED;
    }

    // The default of a setting the manifest declares, typed as config.get returns it; undefined for any other key.
    AMPIFY_NATIVE(ConfigDeclared) {
        ScriptExtension* ext = Owner(ctx);
        std::string key = String(ctx, argc, argv, 0).value_or("");
        const SettingSpec* spec = ext->manifest().Setting(key);
        if (!spec) return JS_UNDEFINED;
        const std::string& value = spec->defaultValue;
        if (spec->type == SettingSpec::Type::Toggle) return JS_NewBool(ctx, value == "true");
        if (spec->type == SettingSpec::Type::Number) {
            double number = 0;
            std::from_chars(value.data(), value.data() + value.size(), number);
            return JS_NewFloat64(ctx, number);
        }
        return JS_NewStringLen(ctx, value.data(), value.size());
    }

    AMPIFY_NATIVE(ConfigSet) {
        ScriptExtension* ext = Owner(ctx);
        std::string key = String(ctx, argc, argv, 0).value_or("");
        std::string value = String(ctx, argc, argv, 1).value_or("");
        if (!ValidConfigKey(key)) return Throw(ctx, "TypeError", "invalid setting key: " + key);
        HostOf(ext).WriteSetting(ext->manifest().Ref().SettingsPrefix() + key, value);
        return JS_UNDEFINED;
    }
};

}  // namespace

void DefineConfig(api::NativeScope& scope) {
    scope.Function("configGet", ConfigNatives::ConfigGet, 1);
    scope.Function("configDeclared", ConfigNatives::ConfigDeclared, 1);
    scope.Function("configSet", ConfigNatives::ConfigSet, 2);
}

}  // namespace ampify::natives
