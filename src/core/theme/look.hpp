#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../base/settings.hpp"
#include "color.hpp"

namespace ampify::theme {

// What a choice of the settings page would look like, worked out from the files of the theme it names without applying
// it: the colours, the corners and the places a small drawing of the window needs (the Look tab's scene and ideas).
// Pure: the settings, the Windows mode and the folder come from the caller.

enum class BarPlace { Top, Bottom, Centred };

struct Look {
    bool dark = true;
    Argb window;   // behind the panels
    Argb page;
    Argb sidebar;
    Argb bar;
    Argb card;
    Argb text;
    Argb muted;
    Argb accent;
    double gap = 0;       // around the panels, in the window's own pixels
    double corner = 0;    // of the panels
    double barCorner = 0;
    double barShare = 1;  // the bar's width, as a part of the room it stands in (a capsule is narrower)
    BarPlace place = BarPlace::Top;  // of the bar
    bool foldedSidebar = false;

    bool operator==(const Look&) const = default;
};

// Settings of settings.txt to write, by key; nothing removes the key. One choice of the page is one change, so what it
// shows before the click, what the click writes and what Undo writes back are the same thing.
using SettingsChange = std::map<std::string, std::optional<std::string>>;

// Makes `theme` the active one ("" for none). A scheme belongs to the theme it was chosen for, so it goes unless it is
// "auto"; `scheme` names another one.
SettingsChange ThemeChange(const Settings& now, const std::string& theme, const std::string& scheme = {});

void Apply(Settings& settings, const SettingsChange& change);
// What gives back the values the keys of `change` have in `now`.
SettingsChange Reverse(const Settings& now, const SettingsChange& change);
bool Changes(const Settings& now, const SettingsChange& change);

// What the scene's cover is painted with, from its top left to its bottom right: the scene plays a song of its own, so
// a theme that takes the cover's colours has some to take.
inline constexpr std::array<Argb, 3> kSceneCover = {Argb{255, 0xF2, 0xA6, 0x5A}, Argb{255, 0xC9, 0x4F, 0x7C},
                                                    Argb{255, 0x3B, 0x2F, 0x6B}};

Look ReadLook(const std::filesystem::path& kit, const Settings& settings, bool systemDark, int minute = 0);

// ReadLook for one refresh of the page, which asks for some twenty looks and for the same few again and again: each is
// read from the theme once (4 to 5 ms). Never kept for the next refresh, which would miss a file edited meanwhile.
class LookReader {
public:
    LookReader(std::filesystem::path kit, bool systemDark, int minute = 0)
        : m_kit(std::move(kit)), m_systemDark(systemDark), m_minute(minute) {}

    Look Read(const Settings& settings);

private:
    std::filesystem::path m_kit;
    bool m_systemDark;
    int m_minute;
    std::map<std::vector<std::string>, Look> m_looks;  // by the settings a look is read from
};

// The colour a value of a theme paints over `under`: a plain colour, the tint of acrylic(...) or liquid-glass(...) at
// its opacity, the first stop of a gradient. Nothing for `transparent`, an image or the artwork.
std::optional<Argb> PaintedColour(std::string_view value, Argb under);

// Between two looks, `part` from 0 to 1: the colours and the sizes. What has no middle (the bar's place, the folded
// sidebar) is `to`'s; the scene moves its boxes itself.
Look Between(const Look& from, const Look& to, double part);

// The boxes of the drawing in a window of `width` by `height`, whose own pixels are `scale` times smaller than those
// of a real one.
struct SceneBox {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;

    bool operator==(const SceneBox&) const = default;
};
struct SceneBoxes {
    SceneBox sidebar;
    SceneBox page;
    SceneBox bar;
};
SceneBoxes PlaceScene(const Look& look, double width, double height, double scale);
SceneBoxes Between(const SceneBoxes& from, const SceneBoxes& to, double part);

// A whole look proposed in one click with the theme in use.
struct LookIdea {
    std::string textKey;  // its name among the texts of the page
    SettingsChange change;
};
// At most `most` ideas that would change what the window looks like now, the most telling first.
std::vector<LookIdea> LookIdeas(LookReader& reader, const Settings& settings, std::size_t most);

}  // namespace ampify::theme
