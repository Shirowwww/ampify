#include "snippets.hpp"

#include <algorithm>
#include <system_error>

#include "../extensions/element_ref.hpp"
#include "library.hpp"
#include "mode_colours.hpp"

namespace ampify::theme {

namespace {

// The text of a dictionary without its XML declaration, which may only appear at the start of a document.
std::string WithoutDeclaration(const std::string& xaml) {
    size_t start = xaml.find("<?xml");
    if (start == std::string::npos) return xaml;
    size_t end = xaml.find("?>", start);
    if (end == std::string::npos) return xaml;
    return xaml.substr(0, start) + xaml.substr(end + 2);
}

void AddLayer(const Theme& source, int layer, Theme& composed) {
    for (Assignment assignment : source.assignments) {
        assignment.layer += layer;  // keeps the theme's own -1 layer (color.ini translated) below its user.css
        composed.assignments.push_back(std::move(assignment));
    }
}

// --card-background, a snippet's way to the cards of every page, Apple's and Ampify's: it has no colors.ini. Only where
// the theme paints them: WinUI's own are a veil already.
void PaintCards(Theme& composed) {
    if (!composed.dark) return;
    const ModeColours wanted = ModeColoursOf(composed.variables, "card-background", composed.palette);
    const std::optional<Argb>& colour = *composed.dark ? wanted.dark : wanted.light;
    if (!colour) return;
    constexpr const char* kCards[] = {"CardBackgroundFillColorDefaultBrush", "CardBackgroundFillColorSecondaryBrush",
                                      "CardStrokeColorDefaultBrush"};
    for (ResourceOverride& brush : composed.resources) {
        const bool card = std::any_of(std::begin(kCards), std::end(kCards), [&](const char* key) { return brush.key == key; });
        if (card) brush.value = {ValueKind::Color, ToXamlColor(*colour)};
    }
}

}  // namespace

std::vector<std::string> ListSnippetFolders(const std::filesystem::path& root) {
    return ListFoldersHolding(root, kSnippetFiles);
}

std::vector<std::string> EnabledSnippets(const Settings& settings, const std::vector<std::string>& installed) {
    std::vector<std::string> enabled;
    for (const std::string& id : installed) {
        if (IsElementOn(settings, {ElementKind::Snippet, id})) enabled.push_back(id);
    }
    std::sort(enabled.begin(), enabled.end());
    return enabled;
}

std::string CombineDictionaries(const std::vector<std::string>& dictionaries) {
    std::vector<const std::string*> kept;
    for (const std::string& xaml : dictionaries) {
        if (!xaml.empty() && !IsEmptyDictionary(xaml)) kept.push_back(&xaml);
    }
    if (kept.empty()) return {};
    if (kept.size() == 1) return *kept.front();

    std::string combined =
        "<ResourceDictionary xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\"\n"
        "                    xmlns:x=\"http://schemas.microsoft.com/winfx/2006/xaml\">\n"
        "  <ResourceDictionary.MergedDictionaries>\n";
    for (const std::string* xaml : kept) combined += WithoutDeclaration(*xaml) + "\n";
    combined += "  </ResourceDictionary.MergedDictionaries>\n</ResourceDictionary>\n";
    return combined;
}

Theme ComposeTheme(const Theme* theme, const std::vector<std::shared_ptr<const Theme>>& snippets, const Theme* layout) {
    // The theme as a whole, so a field it gains is composed too; its problems stay its own.
    const bool hasTheme = theme && theme->usable;
    Theme composed = hasTheme ? *theme : Theme{};
    composed.usable = true;
    composed.problems.clear();
    std::vector<std::string> dictionaries;
    std::vector<std::string> names;
    if (hasTheme) dictionaries.push_back(theme->resourceDictionary);

    int layer = 1;
    for (const std::shared_ptr<const Theme>& snippet : snippets) {
        if (!snippet || !snippet->usable) continue;
        names.push_back(snippet->id);
        dictionaries.push_back(snippet->resourceDictionary);
        AddLayer(*snippet, layer++, composed);
        // Its :root variables too, for what Ampify reads of them (--panel-radius, --artwork-veil, --mini-window). A
        // snippet starts from the theme's: only what it changed is taken, so a later one keeps an earlier one's.
        for (const auto& [name, value] : snippet->variables) {
            auto own = hasTheme ? theme->variables.find(name) : composed.variables.end();
            if (hasTheme && own != theme->variables.end() && own->second == value) continue;
            composed.variables[name] = value;
        }
        for (const auto& [role, value] : snippet->fonts) {
            FontRole& merged = composed.fonts[role];
            if (!value.family.empty()) merged.family = value.family;
            if (!value.weight.empty()) merged.weight = value.weight;
            if (!value.size.empty()) merged.size = value.size;
        }
    }

    if (layout) AddLayer(*layout, layer, composed);
    ShareRoomInFixedSlots(composed, layout);
    KeepTogglesAtTheRightEnd(composed);
    KeepLcdVeilInItsArtwork(composed);

    PaintCards(composed);
    composed.resourceDictionary = CombineDictionaries(dictionaries);
    if (composed.name.empty()) composed.name = names.empty() ? std::string("layout") : std::string("snippets");
    if (!names.empty()) {
        composed.name += " + ";
        for (size_t i = 0; i < names.size(); i++) composed.name += (i ? ", " : "") + names[i];
    }
    return composed;
}

}  // namespace ampify::theme
