#include "setting_reach.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "builtins.hpp"
#include "files.hpp"
#include "snippets.hpp"
#include "theme.hpp"
#include "theme_settings.hpp"
#include "../extensions/manifest.hpp"
#include "../kit/kit_layout.hpp"
#include "../base/settings.hpp"
#include "../base/settings_catalog.hpp"
#include "../base/text_util.hpp"

namespace ampify::theme {

namespace {

constexpr std::string_view kBarPosition = "bar-position";
constexpr std::string_view kSongScale = "song-scale";
constexpr std::string_view kGap = "gap";
constexpr std::string_view kPanelRadius = "panel-radius";

// Variables Ampify reads from the composed theme itself, outside any rule (panel_radius.hpp, mini_layout.hpp,
// Theme::Material, theme_service.cpp), and the font roles (fonts.hpp).
bool EngineReads(std::string_view name) {
    return name == "panel-radius" || name == "popup-background" || name == "card-background" || name == "artwork-veil" || name == "mini-window" ||
           name == "window-material" || name.starts_with("font-");
}

// The names of the variables a value reads, lower case and without "--".
void AddReads(std::string_view value, std::set<std::string>& names) {
    constexpr std::string_view kVar = "var(--";
    for (std::size_t at = value.find(kVar); at != std::string_view::npos; at = value.find(kVar, at + 1)) {
        std::size_t start = at + kVar.size();
        std::size_t end = start;
        while (end < value.size() && (std::isalnum(static_cast<unsigned char>(value[end])) || value[end] == '-' ||
                                      value[end] == '_')) {
            end++;
        }
        if (end > start) names.insert(ToLowerAscii(value.substr(start, end - start)));
    }
}

std::set<std::string> ReadsOf(const Rule& rule) {
    std::set<std::string> names;
    for (const Declaration& declaration : rule.declarations) AddReads(declaration.value, names);
    return names;
}

std::string DefinedName(const Declaration& declaration) {
    return declaration.property.starts_with("--") ? ToLowerAscii(std::string_view(declaration.property).substr(2))
                                                  : std::string();
}

bool ConditionHolds(const SettingCondition& condition, const std::map<std::string, std::string>& values) {
    auto it = values.find(condition.key);
    if (it == values.end()) return false;
    bool equal = condition.value ? ToLowerAscii(it->second) == ToLowerAscii(*condition.value) : it->second == "true";
    return equal != condition.negated;
}

// Every condition holds but those on `free`, the setting looked at, whose value may change.
bool HoldsBut(const Rule& rule, const std::map<std::string, std::string>& values, std::string_view free) {
    return std::ranges::all_of(rule.settings, [&](const SettingCondition& condition) {
        return condition.key == free || ConditionHolds(condition, values);
    });
}

bool ConditionsOn(const Rule& rule, std::string_view key) {
    return std::ranges::any_of(rule.settings, [&](const SettingCondition& condition) { return condition.key == key; });
}

// The variables something reads: the engine, the other layers, the rules that hold, the keyframes, and the :root
// variables that hold and feed one of those.
std::set<std::string> UsedVariables(const Stylesheet& sheet, const std::map<std::string, std::string>& values,
                                    std::string_view free, const std::vector<std::string>& readElsewhere) {
    std::set<std::string> used(readElsewhere.begin(), readElsewhere.end());
    for (const Rule& rule : sheet.rules) {
        if (!rule.root && HoldsBut(rule, values, free)) used.merge(ReadsOf(rule));
    }
    for (const Keyframes& frames : sheet.keyframes) {
        for (const KeyframeStop& stop : frames.stops) {
            for (const Declaration& declaration : stop.declarations) AddReads(declaration.value, used);
        }
    }
    for (bool grew = true; grew;) {
        grew = false;
        for (const Rule& rule : sheet.rules) {
            if (!rule.root || !HoldsBut(rule, values, free)) continue;
            for (const Declaration& declaration : rule.declarations) {
                std::string name = DefinedName(declaration);
                if (!used.contains(name) && !EngineReads(name)) continue;
                std::set<std::string> reads;
                AddReads(declaration.value, reads);
                for (const std::string& read : reads) grew = used.insert(read).second || grew;
            }
        }
    }
    return used;
}

bool RootDefinesUsed(const Rule& rule, const std::set<std::string>& used) {
    return std::ranges::any_of(rule.declarations, [&](const Declaration& declaration) {
        std::string name = DefinedName(declaration);
        return used.contains(name) || EngineReads(name);
    });
}

bool Reaches(const Stylesheet& sheet, std::string_view free, std::string_view variable,
             const std::map<std::string, std::string>& values, const std::vector<std::string>& readElsewhere) {
    std::set<std::string> used = UsedVariables(sheet, values, free, readElsewhere);
    if (used.contains(std::string(variable)) || EngineReads(variable)) return true;
    if (free.empty()) return false;
    // A block of its own that holds otherwise: switching the setting switches it.
    return std::ranges::any_of(sheet.rules, [&](const Rule& rule) {
        if (!ConditionsOn(rule, free) || !HoldsBut(rule, values, free)) return false;
        return rule.root ? RootDefinesUsed(rule, used) : !rule.declarations.empty();
    });
}

// The values `key` may take, to find one under which a setting would act: the places of the bar, a choice's options,
// a toggle's two states, else the values the stylesheet's conditions name.
std::vector<std::string> AlternativesOf(std::string_view key, const Stylesheet& sheet,
                                        const std::vector<SettingSpec>& specs) {
    if (key == kBarPosition) return {"Top", "Bottom", "Centred"};
    auto spec = std::ranges::find(specs, key, &SettingSpec::key);
    if (spec != specs.end() && spec->type == SettingSpec::Type::Choice) return spec->options;
    if (spec != specs.end() && spec->type == SettingSpec::Type::Toggle) return {"true", "false"};
    std::vector<std::string> named;
    for (const Rule& rule : sheet.rules) {
        for (const SettingCondition& condition : rule.settings) {
            if (condition.key == key && condition.value && std::ranges::find(named, *condition.value) == named.end()) {
                named.push_back(*condition.value);
            }
        }
    }
    return named;
}

// The one setting whose change would make `key` act, the place of the bar first; an empty reason when none alone can.
IdleReason ReasonFor(const Stylesheet& sheet, std::string_view key, const std::map<std::string, std::string>& values,
                     const std::vector<SettingSpec>& specs, const std::vector<std::string>& readElsewhere) {
    std::vector<std::string> blockers{std::string(kBarPosition)};
    for (const Rule& rule : sheet.rules) {
        for (const SettingCondition& condition : rule.settings) {
            if (condition.key != key && std::ranges::find(blockers, condition.key) == blockers.end()) {
                blockers.push_back(condition.key);
            }
        }
    }
    for (const std::string& blocker : blockers) {
        auto now = values.find(blocker);
        if (now == values.end()) continue;
        for (const std::string& other : AlternativesOf(blocker, sheet, specs)) {
            if (ToLowerAscii(other) == ToLowerAscii(now->second)) continue;
            std::map<std::string, std::string> changed = values;
            changed[blocker] = other;
            if (SettingReaches(sheet, key, changed, readElsewhere)) return {blocker, now->second};
        }
    }
    return {};
}

// One layer as the settings page sees it: its stylesheet, its settings with their values now, and what it declares.
struct Layer {
    std::string id;
    Stylesheet sheet;
    std::map<std::string, std::string> values;
    std::vector<SettingSpec> specs;
    bool scripted = false;
};

std::optional<Layer> ReadLayer(const std::filesystem::path& folder, const Theme& loaded) {
    if (!loaded.usable) return std::nullopt;
    Layer layer;
    layer.id = loaded.id;
    layer.values = loaded.settings;
    layer.scripted = std::filesystem::exists(folder / "main.js");
    FolderFiles files(folder);
    if (std::optional<std::string> css = files.Read("user.css")) layer.sheet = ParseThemeStylesheet(*css);
    if (std::optional<std::string> manifest = files.Read("manifest.json")) {
        layer.specs = DeclaredSettings(*manifest);
    }
    return layer;
}

// The variables every layer but `self` reads, whatever their conditions: one layer may read another's.
std::vector<std::string> ReadByOthers(const std::vector<Layer>& layers, const Layer& self) {
    std::set<std::string> reads;
    for (const Layer& layer : layers) {
        if (&layer == &self) continue;
        for (const Rule& rule : layer.sheet.rules) reads.merge(ReadsOf(rule));
    }
    return {reads.begin(), reads.end()};
}

std::map<std::string, IdleReason> IdleOf(const Layer& layer, const std::vector<std::string>& readElsewhere) {
    std::map<std::string, IdleReason> idle;
    if (layer.scripted) return idle;
    for (const SettingSpec& spec : layer.specs) {
        // A choice that moves the bar (barPlaces) acts through the manifest, not the stylesheet.
        if (spec.key == kBarPosition || !spec.barPlaces.empty()) continue;
        if (SettingReaches(layer.sheet, spec.key, layer.values, readElsewhere)) continue;
        idle[spec.key] = ReasonFor(layer.sheet, spec.key, layer.values, layer.specs, readElsewhere);
    }
    return idle;
}

}  // namespace

bool SettingReaches(const Stylesheet& sheet, std::string_view key, const std::map<std::string, std::string>& values,
                    const std::vector<std::string>& readElsewhere) {
    return Reaches(sheet, key, "setting-" + ToLowerAscii(key), values, readElsewhere);
}

bool VariableReaches(const Stylesheet& sheet, std::string_view variable,
                     const std::map<std::string, std::string>& values, const std::vector<std::string>& readElsewhere) {
    return Reaches(sheet, "", ToLowerAscii(variable), values, readElsewhere);
}

KitSettingReach ReadSettingReach(const std::filesystem::path& kit) {
    Settings settings;
    settings.Load(kit / kSettingsFile);
    ThemeSettings wanted = ReadThemeSettings(settings);
    LoadOptions options;
    options.playbar = ChoiceOf(settings, kPlaybarKey);
    options.songRoom = ChoiceOf(settings, kSongRoomKey);
    options.topbar = ChoiceOf(settings, kTopbarKey);
    options.panelGap = ChoiceOf(settings, kPanelGapKey);
    options.panelCorners = ChoiceOf(settings, kPanelCornersKey);

    std::vector<Layer> layers;  // the theme first when there is one, then the snippets
    std::optional<Theme> theme;
    if (std::string active = ActiveThemeId(settings); !active.empty()) {
        std::filesystem::path folder = kit / "themes" / Utf8ToPath(active);
        options.settings = ReadThemeValues(settings, active);
        FolderFiles files(folder);
        theme = LoadTheme(active, GenericPathToUtf8(folder), files, options);
        if (std::optional<Layer> layer = ReadLayer(folder, *theme)) layers.push_back(std::move(*layer));
    }
    const bool hasThemeLayer = !layers.empty();
    const Theme* base = theme && theme->usable ? &*theme : nullptr;
    const std::filesystem::path snippetRoot = kit / "snippets";
    for (const std::string& id : EnabledSnippets(settings, ListSnippetFolders(snippetRoot))) {
        const std::filesystem::path folder = snippetRoot / Utf8ToPath(id);
        FolderFiles files(folder);
        LoadOptions own = options;
        own.settings = ReadSnippetValues(settings, id);
        Theme loaded = LoadSnippet(id, GenericPathToUtf8(folder), files, base, own);
        if (std::optional<Layer> layer = ReadLayer(folder, loaded)) layers.push_back(std::move(*layer));
    }
    // Ampify's own bar, under a theme that leaves the bar to it: it declares nothing, but what it reads counts.
    const std::optional<Theme> ampifyBar = LoadPlaybarLayout(base, options);
    if (ampifyBar && ampifyBar->usable) {
        Layer bar;
        bar.id = ampifyBar->id;
        bar.sheet = ParseThemeStylesheet(PlaybarLayoutCss());
        bar.values = ampifyBar->settings;
        layers.push_back(std::move(bar));
    }

    KitSettingReach reach;
    for (std::size_t index = 0; index < layers.size(); index++) {
        std::map<std::string, IdleReason> idle = IdleOf(layers[index], ReadByOthers(layers, layers[index]));
        if (index == 0 && hasThemeLayer) {
            reach.theme = std::move(idle);
        } else if (!idle.empty()) {
            reach.snippets[layers[index].id] = std::move(idle);
        }
    }

    // apple.songRoom: Ampify's own bar reads song-scale wherever it goes; a theme that places the bar itself and the
    // snippets may read it too. The bar is named as the reason only when another place of it would let it act.
    const bool ampifyPlacesBar = !base || base->LeavesBarToAmpify();
    auto songRoomActsAt = [&](const std::optional<std::string>& place) {
        if (place ? ampifyPlacesBar && ToLowerAscii(*place) != "top" : ampifyBar.has_value()) return true;
        for (const Layer& layer : layers) {
            std::map<std::string, std::string> values = layer.values;
            if (place) values[std::string(kBarPosition)] = *place;
            if (layer.scripted || VariableReaches(layer.sheet, kSongScale, values)) return true;
        }
        return false;
    };
    if (!songRoomActsAt(std::nullopt)) {
        auto known = base ? base->settings.find(std::string(kBarPosition)) : std::map<std::string, std::string>::const_iterator{};
        std::string place = base && known != base->settings.end() ? known->second : PlaybarPlace(options.playbar, std::nullopt);
        const bool moving = songRoomActsAt("Bottom") || songRoomActsAt("Centred");
        reach.songRoom = moving ? IdleReason{std::string(kBarPosition), place} : IdleReason{};
    }
    // Apple's own look has no panels, nor has a theme that keeps its layout. A theme or a snippet may read one alone.
    auto read = [&](std::string_view variable) {
        return std::any_of(layers.begin(), layers.end(), [&](const Layer& layer) {
            return layer.scripted || VariableReaches(layer.sheet, variable, layer.values);
        });
    };
    if (!read(kGap)) reach.panelGap = IdleReason{};
    if (!read(kPanelRadius)) reach.panelCorners = IdleReason{};
    return reach;
}

}  // namespace ampify::theme
