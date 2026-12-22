#pragma once

// Which settings change nothing with the values the others hold now, read from the stylesheets themselves: a setting
// acts through its @setting blocks and its variable (var(--setting-<key>)), and both may sit only inside blocks of
// another setting that do not hold, such as Cosy's artwork size while the playback bar is at the top. Ampify's
// settings page greys such a setting out and says why. Nothing is declared for it: a manifest field would make the
// releases before this one refuse the whole catalog.

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "css.hpp"

namespace ampify::theme {

// Why a setting changes nothing: the setting in the way and the value it holds. `key` is "bar-position" for the place
// of the playback bar (apple.playbar), else a setting of the same element. Empty when no single setting can be named.
struct IdleReason {
    std::string key;
    std::string value;

    bool operator==(const IdleReason&) const = default;
};

// Whether `key` reaches something in `sheet` while the settings hold `values` (by key, bar-position included): a rule
// it conditions or a variable it feeds, through other variables, used by a rule whose other conditions hold. @media
// blocks and selectors count as holding: the window's size and Apple's pages change on their own. `readElsewhere`:
// variables read outside this stylesheet (by the engine, or by other layers), which count as used.
bool SettingReaches(const Stylesheet& sheet, std::string_view key, const std::map<std::string, std::string>& values,
                    const std::vector<std::string>& readElsewhere = {});

// The same for a variable rather than a setting (song-scale, which apple.songRoom sets).
bool VariableReaches(const Stylesheet& sheet, std::string_view variable,
                     const std::map<std::string, std::string>& values,
                     const std::vector<std::string>& readElsewhere = {});

// What the settings page shows for the active theme, the snippets switched on and Ampify's own apple.songRoom:
// each setting that changes nothing now, with the reason. A key that acts is not listed.
struct KitSettingReach {
    std::map<std::string, IdleReason> theme;                            // by the theme's setting key
    std::map<std::string, std::map<std::string, IdleReason>> snippets;  // by snippet id, then key
    std::optional<IdleReason> songRoom;                                 // apple.songRoom
    std::optional<IdleReason> panelGap;                                 // apple.panelGap
    std::optional<IdleReason> panelCorners;                             // apple.panelCorners

    bool operator==(const KitSettingReach&) const = default;
};

// Reads settings.txt, the active theme and the snippets switched on under `kit` as the theme service loads them.
// An element with a script (main.js) may read its settings itself: none of its settings is listed.
KitSettingReach ReadSettingReach(const std::filesystem::path& kit);

}  // namespace ampify::theme
