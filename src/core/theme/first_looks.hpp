#pragma once

#include <span>
#include <string>
#include <string_view>

#include "look.hpp"

namespace ampify::theme {

// The looks proposed at the first start of Ampify, when no theme is installed yet: what each would make of the window is
// known here, so the panel draws it before anything is downloaded. tests/theme/look_tests.cpp holds each row against
// the theme's own files, and prints the row to write when a theme changed.
struct FirstLook {
    std::string_view theme;  // its id in the catalog
    std::string_view name;
    bool followsWindows;     // it has a light variant, for a Windows in light mode
    Look dark;
    Look light;              // the same as `dark` without a light variant

    const Look& For(bool systemDark) const { return systemDark ? dark : light; }
};

std::span<const FirstLook> FirstLooks();

// What choosing it writes to settings.txt once it is installed.
SettingsChange FirstLookChange(const Settings& now, const FirstLook& look, bool systemDark);

}  // namespace ampify::theme
