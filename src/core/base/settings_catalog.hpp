#pragma once

// The keys of settings.txt that Ampify itself reads: what each holds, what applies while it is not set and the values
// it accepts. One row per key in settings_catalog.cpp, read by the kernel, the launcher, Ampify's settings page and the
// command line; docs/cli.md describes the same rows, and a test compares the two.

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "settings.hpp"
#include "settings_keys.hpp"

namespace ampify {

enum class SettingKind { Toggle, Choice, Integer, Number, Text };

// What a Text value must look like, beyond fitting on one line. `ampify config` refuses the rest (cli/commands.cpp).
enum class SettingFormat {
    Any, ElementId, SchemeName, Schedule, Accent, CatalogAddress, Language, LaunchFlags, RemoteToken, MidiMap
};

// A value a choice offers, with the i18n key of its text on Ampify's settings page.
struct SettingOption {
    std::string_view value;
    std::string_view labelKey;
};

struct KitSetting {
    std::string_view key;  // a whole key, or for a family the prefix its keys start with
    SettingKind kind = SettingKind::Text;
    std::string_view fallback;  // what applies while the key is not set, as `ampify config <key>` prints it
    std::string_view note;      // that default in words, when the value alone would be empty
    std::vector<SettingOption> options;  // a choice's values, in the order the settings page shows them
    double low = 0;
    double high = 0;  // the range of an Integer or a Number
    std::string_view labelKey;
    std::string_view helpKey;  // a choice of the settings page: the i18n keys of its label and its help
    bool secret = false;       // stays on this computer: left out of exports and profiles, hidden in reports
    std::string_view since;    // the release that brought it, for the "New" mark of the settings page (whats_new.hpp)
    SettingFormat format = SettingFormat::Any;
};

// The whole keys, in the order `ampify config` names them, and the families (extensions.<id>.enabled...).
std::span<const KitSetting> FixedKitSettings();
std::span<const KitSetting> KitSettingFamilies();

// The row of `key`, or of its family; null for a key Ampify does not read.
const KitSetting* FindKitSetting(std::string_view key);

// What `key` holds. In the extensions, apps and snippets families, <id>.enabled is the element's switch.
std::optional<SettingKind> KindOfSetting(std::string_view key);

// An Integer's stored value when it is a whole number in its range, else its default.
int IntegerOf(std::string_view key, const std::optional<std::string>& stored);

// A toggle's stored value when it is a switch word (ParseToggle), else the default of its row; false for a key with
// no row.
bool ToggleOf(const Settings& settings, std::string_view key);

// A choice's stored value when it offers it (in any case), else its default.
std::string ChoiceOf(const Settings& settings, std::string_view key);

// True when the choice `key` offers exactly `value`; its values joined as "a, b, c" (empty for a key with no choices).
bool IsOfferedValue(std::string_view key, std::string_view value);
std::string OfferedValues(std::string_view key);

// theme.active, with an empty value and `none` (in any case) both meaning no theme.
std::string ActiveThemeId(const Settings& settings);

// remote.token, and what an extension or an app asks for under a name such as apiKey or sessionKey (extensions.scrobbler.apiKey).
bool IsSecretSetting(std::string_view key);

// A new remote.token while the stored one is missing or not valid, else nothing: the command line and the kernel
// both create it through this.
std::optional<std::string> RemoteTokenToCreate(const std::optional<std::string>& stored);

// Fills in what a change of `key` needs: a remote.token once remote.enabled is on. True when a value was created.
bool FillDerivedSettings(Settings& settings, std::string_view key);

}  // namespace ampify
