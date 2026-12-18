#pragma once

// One home per setting on Ampify's settings page: where an element declares a setting that one of Ampify's own rows
// already sets for every theme, the element's row leads to that row rather than offering a second control. The
// manifests stay as they are, so a value already stored keeps working and the releases before this one read them.

#include <string_view>

namespace ampify::uirender {

struct SettingHome {
    std::string_view kind;     // the element that repeats the setting: "theme", "snippet" or "extension"
    std::string_view id;
    std::string_view key;      // its setting
    std::string_view home;     // the settings.txt key of Ampify's row that sets it
    std::string_view noteKey;  // the i18n key of the line that says where it is set
};

// The home of an element's setting, or null when its own row sets it.
const SettingHome* HomeOf(std::string_view kind, std::string_view id, std::string_view key);

}  // namespace ampify::uirender
