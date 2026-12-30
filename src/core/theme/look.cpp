#include "look.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

#include "../base/settings_catalog.hpp"
#include "../base/text_util.hpp"
#include "accent.hpp"
#include "files.hpp"
#include "scheme_choice.hpp"
#include "theme.hpp"
#include "theme_settings.hpp"

namespace ampify::theme {

namespace {

constexpr double kReadable = 4.5;       // WCAG AA, for the texts of the scene
constexpr double kReferenceWidth = 1440;  // the window a theme's own widths are thought for
constexpr double kNarrowestBar = 0.45;

// Apple Music's own look: flat, the bar across the top, no gap and no corner.
Look AppleLook(bool dark) {
    Look look;
    look.dark = dark;
    look.window = dark ? Argb{255, 0x20, 0x20, 0x20} : Argb{255, 0xF3, 0xF3, 0xF3};
    look.page = dark ? Argb{255, 0x27, 0x27, 0x27} : Argb{255, 0xFB, 0xFB, 0xFB};
    look.sidebar = look.window;
    look.bar = look.window;
    look.card = dark ? Argb{255, 0x33, 0x33, 0x33} : Argb{255, 0xEB, 0xEB, 0xEB};
    look.text = dark ? Argb{255, 0xFF, 0xFF, 0xFF} : Argb{255, 0x1B, 0x1B, 0x1B};
    look.muted = dark ? Argb{255, 0xB5, 0xB5, 0xB5} : Argb{255, 0x5D, 0x5D, 0x5D};
    look.accent = dark ? Argb{255, 0x00, 0x91, 0xFF} : Argb{255, 0x00, 0x88, 0xFF};
    return look;
}

std::string Hex(Argb color) { return "#" + ToXamlColor(color).substr(3); }

// art-1 to art-3 and the names built on them, as the song playing would give them.
std::map<std::string, std::string> SceneArtwork() {
    std::map<std::string, std::string> variables;
    const std::pair<const char*, Argb> colours[] = {
        {"art-1", kSceneCover[1]},
        {"art-2", kSceneCover[0]},
        {"art-3", kSceneCover[2]},
        {"art-surface", Blend(Argb{0xFF, 0x10, 0x10, 0x14}, kSceneCover[2], 0.4)}};
    for (const char* prefix : {"", "page-"}) {
        for (const auto& [name, color] : colours) {
            variables[std::string(prefix) + name] = Hex(color);
            variables[std::string(prefix) + name + "-hex"] = Hex(color).substr(1);
        }
        variables[std::string(prefix) + "art-text"] = "#ffffff";
    }
    return variables;
}

// `value` with the $names of the palette written out: a variable keeps them as the theme wrote them.
std::string WithPalette(const Theme& theme, const std::string& value) {
    std::string out;
    for (std::size_t at = 0; at < value.size();) {
        std::size_t end = at + 1;
        while (end < value.size() && (std::isalnum(static_cast<unsigned char>(value[end])) || value[end] == '-' || value[end] == '_')) end++;
        const std::optional<Argb> color =
            value[at] == '$' ? theme.palette.Find(std::string_view(value).substr(at + 1, end - at - 1)) : std::nullopt;
        if (color) {
            out += ToXamlColor(*color);
            at = end;
        } else {
            out += value[at++];
        }
    }
    return out;
}

std::string VariableOf(const Theme& theme, std::initializer_list<const char*> names) {
    for (const char* name : names) {
        auto found = theme.variables.find(name);
        if (found != theme.variables.end() && !found->second.empty()) return WithPalette(theme, found->second);
    }
    return {};
}

double NumberOf(const Theme& theme, const char* name, double fallback) {
    const std::string value = VariableOf(theme, {name});
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    return end == value.c_str() || !std::isfinite(number) ? fallback : std::max(0.0, number);
}

Argb PaletteOf(const Theme& theme, std::initializer_list<const char*> names, Argb under, Argb fallback) {
    for (const char* name : names) {
        if (std::optional<Argb> color = theme.palette.Find(name)) return Blend(under, *color, color->a / 255.0);
    }
    return fallback;
}

BarPlace PlaceOf(std::string_view name) {
    const std::string lower = ToLowerAscii(name);
    return lower == "bottom" ? BarPlace::Bottom : lower == "centred" ? BarPlace::Centred : BarPlace::Top;
}

// A window's colour of the other mode is one the theme only shows in that mode.
bool SameMode(Argb color, bool dark) { return (RelativeLuminance(color) < kDarkBelowLuminance) == dark; }

Look LookOf(const Theme& theme, bool systemDark) {
    Look look = AppleLook(theme.dark.value_or(systemDark));
    const Argb black = look.dark ? Argb{255, 0, 0, 0} : Argb{255, 255, 255, 255};
    look.window = PaletteOf(theme, {"main", "SolidBackgroundFillColorBaseBrush"}, black, look.window);
    const Argb flat = look.window;
    const std::string behind = VariableOf(theme, {"window-background"});
    // A window filled with the cover is its middle colour, darkened as the themes that do it veil it.
    if (behind.starts_with("artwork")) {
        look.window = Blend(kSceneCover[1], flat, 0.35);
    } else if (std::optional<Argb> color = PaintedColour(behind, flat); color && SameMode(*color, look.dark)) {
        look.window = *color;
    }
    // A variable has one value for every scheme: a theme of both modes names its light glass apart (--light-pane).
    const bool light = !look.dark;
    const std::string pane = VariableOf(theme, {"panel-background"});
    const std::string glass = light ? VariableOf(theme, {"light-pane", "light-glass", "pane-glass", "glass"})
                                    : VariableOf(theme, {"pane-glass", "glass"});
    const std::string barGlass = light ? VariableOf(theme, {"light-bar", "light-glass", "bar-glass", "capsule-glass", "glass"})
                                       : VariableOf(theme, {"bar-glass", "capsule-glass", "glass"});
    look.page = PaletteOf(theme, {"main", "ApplicationPageBackgroundThemeBrush"}, look.window, look.window);
    if (std::optional<Argb> color = PaintedColour(pane.empty() ? glass : pane, look.window)) {
        look.page = *color;
    } else if (pane == "transparent") {
        look.page = look.window;
    }
    look.sidebar = PaletteOf(theme, {"sidebar"}, look.window, look.page);
    if (std::optional<Argb> color = PaintedColour(glass, look.window)) look.sidebar = *color;
    look.bar = PaletteOf(theme, {"player"}, look.window, look.sidebar);
    if (std::optional<Argb> color = PaintedColour(barGlass, look.window)) look.bar = *color;
    look.card = PaletteOf(theme, {"card", "CardBackgroundFillColorDefaultBrush"}, look.page, look.card);
    look.text = PaletteOf(theme, {"TextFillColorPrimaryBrush", "text"}, look.page, look.text);
    look.muted = PaletteOf(theme, {"TextFillColorSecondaryBrush", "subtext"}, look.page, look.muted);
    look.accent = PaletteOf(theme, {"AccentFillColorDefaultBrush", "button"}, look.page, look.accent);
    look.gap = NumberOf(theme, "gap", 0);
    look.corner = NumberOf(theme, "panel-radius", 0);
    look.barCorner = NumberOf(theme, "bar-radius", look.corner);
    auto place = theme.settings.find("bar-position");
    if (place != theme.settings.end()) look.place = PlaceOf(place->second);
    if (look.place != BarPlace::Top) {
        look.barShare = std::clamp(NumberOf(theme, "capsule-width", kReferenceWidth) / kReferenceWidth, kNarrowestBar, 1.0);
    }
    return look;
}

std::uint8_t Middle(std::uint8_t from, std::uint8_t to, double part) {
    return static_cast<std::uint8_t>(std::lround(from + (to - from) * part));
}

Argb Middle(Argb from, Argb to, double part) {
    return {Middle(from.a, to.a, part), Middle(from.r, to.r, part), Middle(from.g, to.g, part), Middle(from.b, to.b, part)};
}

// All that a look takes from the theme's files.
Look LookFromFiles(const std::filesystem::path& kit, const Settings& settings, bool systemDark, int minute) {
    const ThemeSettings wanted = ReadThemeSettings(settings);
    LoadOptions options;
    options.playbar = ChoiceOf(settings, kPlaybarKey);
    options.panelGap = ChoiceOf(settings, kPanelGapKey);
    options.panelCorners = ChoiceOf(settings, kPanelCornersKey);
    options.artwork = SceneArtwork();
    const bool fromCover = IsArtworkAccent(wanted.accent);
    options.accent = fromCover ? std::optional<Argb>(kSceneCover[0]) : ParseAccent(wanted.accent);
    options.accentFromArtwork = fromCover;

    Look look = AppleLook(systemDark);
    look.place = PlaceOf(PlaybarPlace(options.playbar, std::nullopt));
    if (!wanted.active.empty()) {
        const std::filesystem::path folder = kit / "themes" / Utf8ToPath(wanted.active);
        FolderFiles files(folder);
        options.scheme = ChooseScheme(wanted.scheme, wanted.schedule, ReadSchemes(files), {systemDark, minute},
                                      ReadDefaultScheme(files)).scheme;
        options.settings = ReadThemeValues(settings, wanted.active);
        if (!options.accent && ReadsArtworkAccent(files)) {
            options.accent = kSceneCover[0];
            options.accentFromArtwork = true;
        }
        const Theme theme = LoadTheme(wanted.active, GenericPathToUtf8(folder), files, options);
        if (theme.usable) look = LookOf(theme, systemDark);
    }
    if (options.accent && !options.accentFromArtwork) look.accent = *options.accent;
    if (wanted.active.empty() && options.accent) look.accent = *options.accent;
    look.text = ReadableOn(look.text, look.page, kReadable);
    look.muted = ReadableOn(look.muted, look.page, kReadable);
    return look;
}

// The settings LookFromFiles reads.
std::vector<std::string> SettingsRead(const Settings& settings) {
    const ThemeSettings wanted = ReadThemeSettings(settings);
    std::vector<std::string> read{wanted.active, wanted.scheme, wanted.schedule, wanted.accent, ChoiceOf(settings, kPlaybarKey),
                                  ChoiceOf(settings, kPanelGapKey), ChoiceOf(settings, kPanelCornersKey)};
    for (const auto& [key, value] : ReadThemeValues(settings, wanted.active)) read.insert(read.end(), {key, value});
    return read;
}

double Middle(double from, double to, double part) { return from + (to - from) * part; }

SceneBox Middle(const SceneBox& from, const SceneBox& to, double part) {
    return {Middle(from.x, to.x, part), Middle(from.y, to.y, part), Middle(from.width, to.width, part),
            Middle(from.height, to.height, part)};
}

}  // namespace

SettingsChange ThemeChange(const Settings& now, const std::string& theme, const std::string& scheme) {
    SettingsChange change{{kThemeActiveKey, theme.empty() ? std::string("none") : theme}};
    if (!scheme.empty()) {
        change[kThemeSchemeKey] = scheme;
    } else if (now.GetString(kThemeSchemeKey, "") != "auto" && ActiveThemeId(now) != theme) {
        change[kThemeSchemeKey] = std::nullopt;
    }
    return change;
}

void Apply(Settings& settings, const SettingsChange& change) {
    for (const auto& [key, value] : change) {
        if (value) {
            settings.Set(key, *value);
        } else {
            settings.Remove(key);
        }
    }
}

SettingsChange Reverse(const Settings& now, const SettingsChange& change) {
    SettingsChange back;
    for (const auto& [key, value] : change) back[key] = now.Get(key);
    return back;
}

bool Changes(const Settings& now, const SettingsChange& change) {
    return std::any_of(change.begin(), change.end(), [&](const auto& entry) { return now.Get(entry.first) != entry.second; });
}

std::optional<Argb> PaintedColour(std::string_view value, Argb under) {
    const std::size_t start = value.find('#');
    if (start == std::string_view::npos) return std::nullopt;
    std::size_t end = start + 1;
    while (end < value.size() && std::isxdigit(static_cast<unsigned char>(value[end]))) end++;
    std::optional<Argb> color = ParseColor(value.substr(start, end - start));
    if (!color) return std::nullopt;
    double alpha = color->a / 255.0;
    // The number right after the tint of acrylic(tint, opacity) or liquid-glass(tint, opacity, ...).
    const bool glass = value.find("acrylic(") != std::string_view::npos || value.find("liquid-glass(") != std::string_view::npos;
    if (glass && end < value.size() && value[end] == ',') {
        const std::string rest(value.substr(end + 1));
        char* stop = nullptr;
        const double opacity = std::strtod(rest.c_str(), &stop);
        if (stop != rest.c_str() && std::isfinite(opacity)) alpha *= std::clamp(opacity, 0.0, 1.0);
    }
    return Blend(under, *color, alpha);
}

Look ReadLook(const std::filesystem::path& kit, const Settings& settings, bool systemDark, int minute) {
    return LookReader(kit, systemDark, minute).Read(settings);
}

Look LookReader::Read(const Settings& settings) {
    std::vector<std::string> read = SettingsRead(settings);
    auto known = m_looks.find(read);
    if (known == m_looks.end()) {
        known = m_looks.emplace(std::move(read), LookFromFiles(m_kit, settings, m_systemDark, m_minute)).first;
    }
    Look look = known->second;
    look.foldedSidebar = ChoiceOf(settings, kSidebarKey) == "hover";
    return look;
}

Look Between(const Look& from, const Look& to, double part) {
    if (part >= 1) return to;
    Look look = to;
    look.window = Middle(from.window, to.window, part);
    look.page = Middle(from.page, to.page, part);
    look.sidebar = Middle(from.sidebar, to.sidebar, part);
    look.bar = Middle(from.bar, to.bar, part);
    look.card = Middle(from.card, to.card, part);
    look.text = Middle(from.text, to.text, part);
    look.muted = Middle(from.muted, to.muted, part);
    look.accent = Middle(from.accent, to.accent, part);
    look.gap = Middle(from.gap, to.gap, part);
    look.corner = Middle(from.corner, to.corner, part);
    look.barCorner = Middle(from.barCorner, to.barCorner, part);
    look.barShare = Middle(from.barShare, to.barShare, part);
    return look;
}

SceneBoxes PlaceScene(const Look& look, double width, double height, double scale) {
    constexpr double kOpenSidebar = 0.23;   // of the window's width, as Apple Music opens it at the width a scene draws
    constexpr double kFoldedSidebar = 0.07;
    constexpr double kBar = 0.13;           // of its height
    const double gap = std::min(look.gap / scale, height * 0.06);
    const double sidebar = std::round(width * (look.foldedSidebar ? kFoldedSidebar : kOpenSidebar));
    const double bar = std::round(height * kBar);
    const bool top = look.place == BarPlace::Top;
    const double inside = height - bar - gap;  // what the bar leaves to the panels, their own gaps included
    const double panelTop = top ? bar + gap : gap;
    SceneBoxes boxes;
    boxes.sidebar = {gap, panelTop, sidebar, inside - gap};
    boxes.page = {gap * 2 + sidebar, panelTop, width - sidebar - gap * 3, inside - gap};
    const double barWidth = (width - gap * 2) * look.barShare;
    boxes.bar = {(width - barWidth) / 2, top ? gap / 2 : height - bar - gap / 2, barWidth, bar - gap / 2};
    return boxes;
}

SceneBoxes Between(const SceneBoxes& from, const SceneBoxes& to, double part) {
    if (part >= 1) return to;
    return {Middle(from.sidebar, to.sidebar, part), Middle(from.page, to.page, part), Middle(from.bar, to.bar, part)};
}

std::vector<LookIdea> LookIdeas(LookReader& reader, const Settings& settings, std::size_t most) {
    const LookIdea candidates[] = {
        {"idea.barTop", {{kPlaybarKey, "top"}}},
        {"idea.barBottom", {{kPlaybarKey, "bottom"}}},
        {"idea.flat", {{kPanelGapKey, "none"}, {kPanelCornersKey, "square"}}},
        {"idea.airy", {{kPanelGapKey, "large"}, {kPanelCornersKey, "rounder"}}},
        {"idea.cover", {{kThemeAccentKey, "artwork"}}},
        {"idea.folded", {{kSidebarKey, "hover"}}},
        {"idea.violet", {{kThemeAccentKey, "BF5AF2"}}},
    };
    const Look now = reader.Read(settings);
    std::vector<LookIdea> ideas;
    for (const LookIdea& idea : candidates) {
        if (ideas.size() >= most) break;
        Settings changed = settings;
        Apply(changed, idea.change);
        const Look look = reader.Read(changed);
        // A bar at the bottom already, whichever way its buttons stand, needs no "at the bottom".
        const bool sameBar = idea.change.contains(kPlaybarKey) && (look.place == BarPlace::Top) == (now.place == BarPlace::Top);
        if (look != now && !sameBar) ideas.push_back(idea);
    }
    return ideas;
}

}  // namespace ampify::theme
