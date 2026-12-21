#include "setting_homes.hpp"

#include <algorithm>
#include <array>

#include "../base/settings_catalog.hpp"


namespace ampify::uirender {

namespace {

// Fluent's accent: its "Artwork" is the accent row's "Follows the artwork", which holds for every theme.
constexpr std::array kHomes{
    SettingHome{"theme", "fluent", "accent", kThemeAccentKey, "home.accent"},
};

}  // namespace

const SettingHome* HomeOf(std::string_view kind, std::string_view id, std::string_view key) {
    auto found = std::ranges::find_if(kHomes, [&](const SettingHome& home) {
        return home.kind == kind && home.id == id && home.key == key;
    });
    return found == kHomes.end() ? nullptr : &*found;
}

}  // namespace ampify::uirender
