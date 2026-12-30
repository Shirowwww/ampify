#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <share.h>
#endif

#include "../../src/core/extensions/element_ref.hpp"
#include "../../src/core/extensions/element_settings.hpp"
#include "../../src/core/base/journal.hpp"
#include "../../src/core/base/json.hpp"
#include "../../src/core/extensions/manifest.hpp"
#include "../../src/core/ui/mini_layout.hpp"
#include "../../src/core/base/settings.hpp"
#include "../../src/core/base/settings_catalog.hpp"
#include "../../src/core/theme/animation.hpp"
#include "../../src/core/theme/builtins.hpp"
#include "../../src/core/theme/color.hpp"
#include "../../src/core/theme/color_matrix.hpp"
#include "../../src/core/theme/colour_keys.hpp"
#include "../../src/core/theme/css.hpp"
#include "../../src/core/theme/css_values.hpp"
#include "../../src/cli/theme_commands.hpp"
#include "../../src/core/theme/engine.hpp"
#include "../../src/core/theme/fluid_look.hpp"
#include "../../src/core/theme/files.hpp"
#include "../../src/core/theme/fonts.hpp"
#include "../../src/core/theme/glass.hpp"
#include "../../src/core/theme/hover.hpp"
#include "../../src/core/theme/ini.hpp"
#include "../../src/core/theme/inspector.hpp"
#include "../../src/core/theme/layout.hpp"
#include "../../src/core/theme/library.hpp"
#include "../../src/core/theme/pane.hpp"
#include "../../src/core/theme/properties.hpp"
#include "../../src/core/theme/scheme_choice.hpp"
#include "../../src/core/theme/selector.hpp"
#include "../../src/core/theme/session.hpp"
#include "../../src/core/theme/snippets.hpp"
#include "../../src/core/theme/theme.hpp"
#include "../../src/core/theme/accent.hpp"
#include "../../src/core/theme/theme_settings.hpp"
#include "../../src/core/theme/worker.hpp"
#include "../../src/core/theme/value_codec.hpp"
#include "../../src/core/ui/color_extract.hpp"
#include "../../src/core/base/text_util.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace th = ampify::theme;

namespace {

// The rules a test's stylesheet gave, without the one every theme gets (the gliding progress line, see
// Theme_ProgressLineGlidesWithEveryTheme).
size_t OwnRules(const th::Theme& theme) {
    return std::count_if(theme.assignments.begin(), theme.assignments.end(), [](const th::Assignment& assignment) {
        return assignment.selector.text != ".scrubber Rectangle#HorizontalDecreaseRect" &&
               assignment.selector.text != ".search-suggestions Border#SuggestionsContainer";
    });
}

// Theme files held in memory: the tests do not touch the disk.
class MemoryFiles final : public th::FileSource {
public:
    std::map<std::string, std::string> files;

    std::optional<std::string> Read(std::string_view path) override {
        if (!th::IsSafeRelativePath(path)) return std::nullopt;
        auto it = files.find(std::string(path));
        if (it == files.end()) return std::nullopt;
        return it->second;
    }

    bool Exists(std::string_view path) override {
        return th::IsSafeRelativePath(path) && files.count(std::string(path)) > 0;
    }
};

// An interface made of plain data. An element has only the properties it was created with, as a real element has
// only its own. Removing an element makes every later call on it fail, as a closed page does; detaching it only takes
// it out of the snapshot, as a closing menu does with its entries. :hover goes through the same HoverTracker as the
// Windows backend; PointerEnter and PointerExit stand for the pointer events.
class FakeTree final : public th::TreeBackend, private th::HoverTracker::Access {
public:
    struct Element {
        th::NodeInfo info;  // `parent` holds the index of the parent element until Snapshot translates it
        bool alive = true;
        bool detached = false;
        std::map<std::string, th::Value> properties;
    };

    std::vector<Element> elements;
    std::map<std::string, th::Value> resources;
    std::string dictionary;
    int dictionarySets = 0;
    std::set<std::string> refusedProperties;
    int writes = 0;
    std::vector<std::string> written;  // the properties written, in order
    bool singlePrecision = false;      // keeps lengths as WinUI does: 16.8 reads back as 16.799999237060547
    std::set<th::NodeId> followed;  // elements with pointer handlers attached
    int handlersAttached = 0;
    int handlersRemoved = 0;

    // Returns the element id, which is its index plus one. `parent` is an element index, or -1 for a root.
    th::NodeId Add(int parent, std::string type, std::string name, std::map<std::string, th::Value> properties = {}) {
        Element element;
        element.info.id = elements.size() + 1;
        element.info.type = std::move(type);
        element.info.name = std::move(name);
        element.info.parent = parent;
        element.info.depth = parent < 0 ? 0 : elements[parent].info.depth + 1;
        element.properties = std::move(properties);
        elements.push_back(std::move(element));
        return elements.back().info.id;
    }

    void Remove(th::NodeId id) {
        if (Element* element = Find(id)) element->alive = false;
    }

    void Detach(th::NodeId id, bool detached = true) {
        if (Element* element = Find(id)) element->detached = detached;
    }

    bool Alive(th::NodeId id) override { return Find(id) != nullptr; }
    bool DrawsDark(th::NodeId id) override { return dark.count(id) > 0; }
    std::set<th::NodeId> dark;  // elements drawn in the dark mode

    // The children keep the order of the list, so a moved element is listed where it was: the index is not kept.
    bool Reparent(th::NodeId id, th::NodeId parent, int index) override {
        Element* element = Find(id);
        if (!element || !Find(parent)) return false;
        element->info.parent = static_cast<int>(parent) - 1;
        reparented.emplace_back(id, parent, index);
        return true;
    }
    std::vector<std::tuple<th::NodeId, th::NodeId, int>> reparented;  // each move made: element, parent, index

    std::vector<th::NodeInfo> Snapshot() override {
        std::vector<int> position(elements.size(), -1);
        std::vector<th::NodeInfo> nodes;
        std::map<int, int> children;  // live children, by parent element index
        std::vector<int> parentOf;    // the parent element index of each node
        for (size_t i = 0; i < elements.size(); i++) {
            if (!elements[i].alive || elements[i].detached) continue;

            th::NodeInfo info = elements[i].info;
            int parent = elements[i].info.parent;
            info.parent = parent >= 0 ? position[parent] : -1;
            info.position = children[parent]++;
            position[i] = static_cast<int>(nodes.size());
            nodes.push_back(info);
            parentOf.push_back(parent);
        }
        for (size_t k = 0; k < nodes.size(); k++) nodes[k].siblings = children[parentOf[k]];
        return nodes;
    }

    std::optional<th::Value> Read(th::NodeId id, std::string_view property) override {
        return hover.Read(id, property, *this);
    }

    bool Write(th::NodeId id, std::string_view property, const th::Value& value) override {
        return hover.Write(id, property, value, *this);
    }

    // Properties an element shows without holding a value of its own (inherited, from its template).
    std::set<std::pair<th::NodeId, std::string>> notOwn;

    std::optional<th::Value> ReadOriginal(th::NodeId id, std::string_view property) override {
        if (notOwn.count({id, std::string(property)})) return th::kNoOwnValue;
        return Read(id, property);
    }

    std::vector<std::pair<th::NodeId, std::string>> givenBack;  // each original the engine wrote back, in order
    void GaveBack(th::NodeId id, std::string_view property) override { givenBack.emplace_back(id, property); }

    std::optional<th::ViewSize> size;  // the window, for @media; unknown by default
    std::vector<th::MediaQuery> watched;

    std::optional<th::ViewSize> WindowSize() override { return size; }
    void WatchSize(const std::vector<th::MediaQuery>& queries) override { watched = queries; }
    bool watchedOverPages = false;
    void WatchSidebarOverPages(bool watch) override { watchedOverPages = watch; }
    std::map<th::NodeId, th::NodeBox> boxes;  // laid out elements, in the window; none by default
    std::optional<th::NodeBox> Box(th::NodeId id) override {
        auto found = boxes.find(id);
        return found != boxes.end() ? std::optional<th::NodeBox>(found->second) : std::nullopt;
    }
    std::vector<th::Placement> placementWatched;
    void WatchPlacement(const std::vector<th::Placement>& placements) override { placementWatched = placements; }

    bool SetHover(th::NodeId id, const std::vector<th::HoverValue>& values) override {
        bool alive = Find(id) != nullptr;
        if (values.empty()) {
            hover.Set(id, values, *this);
            if (followed.erase(id)) handlersRemoved++;
            return alive;
        }
        if (!alive) return false;
        if (hover.Set(id, values, *this) == th::HoverTracker::Change::Added && followed.insert(id).second) {
            handlersAttached++;
        }
        return true;
    }

    // The backend follows an element with values of its own, and one that another element's values watch.
    void PointerEnter(th::NodeId id) {
        if (followed.count(id) || hover.Uses(id, th::Trigger::Hover)) hover.Enter(id, *this);
    }

    void PointerExit(th::NodeId id) {
        if (followed.count(id) || hover.Uses(id, th::Trigger::Hover)) hover.Exit(id, *this);
    }

    void Press(th::NodeId id, bool pressed) {
        if (followed.count(id) || hover.Uses(id, th::Trigger::Active)) hover.Toggle(id, th::Trigger::Active, pressed, *this);
    }

    void Focus(th::NodeId id, bool focused) {
        if (followed.count(id) || hover.Uses(id, th::Trigger::Focus)) hover.Toggle(id, th::Trigger::Focus, focused, *this);
    }

    // The element is destroyed, as the backend sees it when its weak reference no longer resolves.
    void Destroy(th::NodeId id) {
        Remove(id);
        hover.Forget(id, *this);
    }

    // The value the element shows, whatever the hover.
    th::Value Shown(th::NodeId id, const std::string& property) {
        return ReadRaw(id, property).value_or(th::Value{th::ValueKind::Text, "ABSENT"});
    }

    std::vector<std::string> ResourceKeys() override {
        std::vector<std::string> keys;
        for (const auto& [key, value] : resources) keys.push_back(key);
        return keys;
    }

    std::set<std::string> refusedResources;  // read, but their writes fail (a gradient Ampify cannot recolour)
    std::map<std::string, int> resourceReads;  // by key

    std::optional<th::Value> ReadResource(std::string_view key) override {
        resourceReads[std::string(key)]++;
        auto it = resources.find(std::string(key));
        if (it == resources.end()) return std::nullopt;
        return it->second;
    }

    bool WriteResource(std::string_view key, const th::Value& value) override {
        auto it = resources.find(std::string(key));
        if (it == resources.end() || refusedResources.count(std::string(key))) return false;
        it->second = value;
        writes++;
        return true;
    }

    bool SetDictionary(std::string_view xaml) override {
        dictionarySets++;
        if (xaml.find("REFUSE") != std::string_view::npos) return false;
        dictionary = std::string(xaml);
        return true;
    }

    // The decorative image of each panel and place (::before, ::after), as the panel holds it.
    std::map<std::pair<th::NodeId, th::PseudoElement>, th::Decor> decors;
    int decorsInserted = 0;

    th::DecorChange SetDecor(th::NodeId id, th::PseudoElement slot, const th::Decor* decor) override {
        Element* element = Find(id);
        auto key = std::make_pair(id, slot);
        if (!decor) {
            bool held = decors.erase(key) > 0;
            if (!element) return th::DecorChange::Refused;
            return held ? th::DecorChange::Applied : th::DecorChange::Unchanged;
        }
        if (!element || !element->info.panel) return th::DecorChange::Refused;
        auto known = decors.find(key);
        if (known != decors.end() && known->second == *decor) return th::DecorChange::Unchanged;
        if (known == decors.end()) decorsInserted++;
        decors[key] = *decor;
        return th::DecorChange::Applied;
    }

private:
    std::optional<th::Value> ReadRaw(th::NodeId id, std::string_view property) override {
        Element* element = Find(id);
        if (!element) return std::nullopt;
        auto it = element->properties.find(std::string(property));
        if (it == element->properties.end()) return std::nullopt;
        return it->second;
    }

    bool WriteRaw(th::NodeId id, std::string_view property, const th::Value& value) override {
        Element* element = Find(id);
        if (!element || refusedProperties.count(std::string(property))) return false;
        auto it = element->properties.find(std::string(property));
        if (it == element->properties.end()) return false;
        it->second = value;
        if (singlePrecision && value.kind == th::ValueKind::Length) {
            it->second.text = th::FormatNumber(static_cast<float>(std::stod(value.text)));
        }
        writes++;
        written.emplace_back(property);
        return true;
    }

    Element* Find(th::NodeId id) {
        if (id == 0 || id > elements.size() || !elements[id - 1].alive || unreachable.count(id)) return nullptr;
        return &elements[id - 1];
    }

public:
    std::set<th::NodeId> unreachable;  // listed by the snapshot, gone when reached (a template part never realized)

private:

    th::HoverTracker hover;
};

th::Value Brush(std::string text) {
    return {th::ValueKind::Color, std::move(text)};
}

th::Selector Sel(const char* text) {
    std::string problem;
    std::optional<th::Selector> selector = th::ParseSelector(text, &problem);
    CHECK(selector.has_value());
    if (!selector) {
        ampify::test::ReportFailure(__FILE__, __LINE__, "selector \"" + std::string(text) + "\": " + problem);
        return {};
    }
    return *selector;
}

// The text of a converted value, or PROBLEM followed by the reason.
std::string Converted(const char* css, std::string_view raw, const th::Palette& palette, MemoryFiles& files) {
    const th::PropertySpec* spec = th::FindProperty(css);
    if (!spec) return "UNKNOWN PROPERTY";
    th::ValueContext context{palette, files, "C:/themes/test"};
    th::Conversion conversion = th::ConvertValue(*spec, raw, context);
    return conversion.value ? conversion.value->text : "PROBLEM: " + conversion.problem;
}

th::Theme Load(MemoryFiles& files, th::LoadOptions options = {}) {
    return th::LoadTheme("test", "C:/themes/test", files, options);
}

// The first problem that mentions `fragment`, or an empty string.
std::string ProblemContaining(const th::Theme& theme, std::string_view fragment) {
    for (const std::string& problem : theme.problems) {
        if (problem.find(fragment) != std::string::npos) return problem;
    }
    return {};
}

}  // namespace

TEST_CASE(Color_ReadableOnLiftsAColourTooCloseToItsBackground) {
    const th::Argb darkPlayer{0xFF, 0x1F, 0x1F, 0x1F};
    const th::Argb ink{0xFF, 0x2F, 0x6B, 0x4F};  // a light theme's accent, on Apple's dark full-screen player
    th::Argb lifted = th::ReadableOn(ink, darkPlayer, 3.0);
    CHECK(th::ContrastRatio(lifted, darkPlayer) >= 3.0);
    CHECK(lifted.g > lifted.r);  // still a green, lighter

    // A colour that reads already stays, and on a light background a pale one goes darker.
    const th::Argb blue{0xFF, 0x4F, 0xD1, 0xFF};
    CHECK(th::ReadableOn(blue, darkPlayer, 3.0) == blue);
    const th::Argb white{0xFF, 0xF5, 0xF5, 0xF5};
    const th::Argb pale{0xFF, 0xE8, 0xE2, 0xD6};
    CHECK(th::ContrastRatio(th::ReadableOn(pale, white, 3.0), white) >= 3.0);
}

TEST_CASE(Ini_ReadsSectionsKeysAndComments) {
    th::Ini ini;
    std::vector<std::string> problems =
        ini.Parse("; comment\n[Base]\nAccent = FA2D48\n# another comment\nBackground=#000\n\n[Dark]\nAccent=FFFFFF\n");

    CHECK(problems.empty());
    CHECK(ini.Sections().size() == 2);
    CHECK(ini.Get("base", "accent") == "FA2D48");  // sections and keys are case-insensitive
    CHECK(ini.Get("Dark", "ACCENT") == "FFFFFF");
    CHECK(ini.Get("Dark", "Background") == std::nullopt);
    CHECK(ini.Get("Light", "Accent") == std::nullopt);
}

TEST_CASE(Ini_AndCss_ReadAFileSavedWithAByteOrderMark) {
    th::Ini ini;
    CHECK(ini.Parse("\xEF\xBB\xBF[Night]\nmain = 16131F\n").empty());
    CHECK(ini.Get("Night", "main") == "16131F");

    th::Stylesheet sheet = th::ParseThemeStylesheet("\xEF\xBB\xBF.sidebar { corner-radius: 4 }\n");
    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1);
}

TEST_CASE(Ini_ReportsBadLinesAndKeepsTheRest) {
    th::Ini ini;
    std::vector<std::string> problems = ini.Parse("[Base]\nok = 1\nno equals here\n = 3\n[Broken\nx = 2\n");

    CHECK(problems.size() == 3);
    CHECK(ini.Get("Base", "ok") == "1");
    CHECK(ini.Get("", "x") == "2");  // the key after a broken header is kept, in a section without a name
    CHECK(!problems.empty() && problems[0].find("line 3") != std::string::npos);
}

TEST_CASE(Color_ParsesTheThreeHexForms) {
    CHECK((th::ParseColor("#FFF") == th::Argb{0xFF, 0xFF, 0xFF, 0xFF}));
    CHECK((th::ParseColor("#F80") == th::Argb{0xFF, 0xFF, 0x88, 0x00}));
    CHECK((th::ParseColor("FA2D48") == th::Argb{0xFF, 0xFA, 0x2D, 0x48}));  // the # is optional, as in colors.ini
    CHECK((th::ParseColor("#80FA2D48") == th::Argb{0x80, 0xFA, 0x2D, 0x48}));

    CHECK(!th::ParseColor("#GG0000"));
    CHECK(!th::ParseColor("#12345"));
    CHECK(!th::ParseColor(""));
    CHECK(th::ToXamlColor(th::Argb{0x80, 0xFA, 0x2D, 0x48}) == "#80FA2D48");
}

TEST_CASE(Palette_NamesAreCaseInsensitiveAndUnique) {
    th::Palette palette;
    CHECK((palette.Define("Accent", th::Argb{0xFF, 1, 2, 3})));
    CHECK((!palette.Define("accent", th::Argb{0xFF, 4, 5, 6})));
    CHECK((palette.Find("ACCENT") == th::Argb{0xFF, 1, 2, 3}));
    CHECK(!palette.Find("missing"));
}

TEST_CASE(Css_ParsesSelectorsDeclarationsAndLines) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "/* top */\nGrid#Bar > TextBlock, Button {\n  background: #FFF;\n  visibility: collapsed !important;\n}\n");

    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1);
    if (sheet.rules.size() != 1) return;

    const th::Rule& rule = sheet.rules[0];
    CHECK(rule.selectors.size() == 2);
    CHECK(rule.line == 2);
    CHECK(rule.selectors[0].parts.size() == 2);
    CHECK(rule.selectors[0].parts[0].type == "Grid");
    CHECK(rule.selectors[0].parts[0].name == "Bar");
    CHECK(rule.selectors[0].parts[1].type == "TextBlock");
    CHECK(rule.selectors[0].parts[1].combinator == th::Combinator::Child);

    CHECK(rule.declarations.size() == 2);
    CHECK(rule.declarations[0].property == "background");
    CHECK(rule.declarations[0].value == "#FFF");
    CHECK(rule.declarations[0].line == 3);
    CHECK(!rule.declarations[0].important);
    CHECK(rule.declarations[1].value == "collapsed");
    CHECK(rule.declarations[1].important);
}

TEST_CASE(Css_MediaBlocksGiveTheirRulesACondition) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@media (max-width: 1000px) {\n"
        "    .sidebar { margin: 1 }\n"
        "    Border { width: 2 }\n"
        "}\n"
        "Grid { margin: 2 }\n"
        "@media screen and (min-width: 600) and (max-height: 900px) { A { width: 1 } }\n"
        "@media (orientation: portrait) { B { width: 1 } }\n"
        "@supports (display: grid) { C { width: 1 } }\n"
        "@media (max-width: 500) { :root { --x: 1; } }\n"
        "D { width: 3 }\n");

    CHECK(sheet.rules.size() == 5);
    if (sheet.rules.size() != 5) return;
    CHECK(sheet.rules[0].media && sheet.rules[0].media->maxWidth == 1000);
    CHECK(sheet.rules[0].line == 2);
    CHECK(sheet.rules[1].media && sheet.rules[1].selectors[0].parts[0].type == "Border");
    CHECK(!sheet.rules[2].media);
    CHECK(sheet.rules[2].line == 5);
    const std::optional<th::MediaQuery>& both = sheet.rules[3].media;
    CHECK(both && both->minWidth == 600 && both->maxHeight == 900);
    CHECK(both && both->Matches(800, 700) && !both->Matches(500, 700) && !both->Matches(800, 1000));
    CHECK(sheet.rules[4].selectors[0].parts[0].type == "D");
    CHECK(sheet.problems.size() == 3);  // orientation, @supports, a :root inside @media
}

TEST_CASE(Css_SkipsBadRulesAndKeepsTheOthers) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "Grid > { color: red; }\n"
        "@import url(x.css);\n"
        "Grid#A { margin: 4 }\n"
        "Deep > > Grid { width: 1 }\n"
        "TextBlock { font-size 12 }\n");

    CHECK(sheet.problems.size() == 4);
    CHECK(sheet.rules.size() == 2);  // Grid#A, and TextBlock whose one declaration is refused
    if (sheet.rules.size() == 2) {
        CHECK(sheet.rules[0].selectors[0].parts[0].name == "A");
        CHECK(sheet.rules[1].declarations.empty());
    }
}

TEST_CASE(Css_ClassesStandForThePathsToApplesZones) {
    th::Stylesheet sheet =
        th::ParseThemeStylesheet(".sidebar { margin: 8 }\n.card:hover, .playbar Button { opacity: 0.5 }\n");

    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 2);
    if (sheet.rules.size() != 2) return;

    const th::Selector& sidebar = sheet.rules[0].selectors.at(0);
    CHECK(sidebar.text == ".sidebar");
    CHECK(sidebar.parts.size() == 6);
    CHECK(sidebar.parts.front().name == "NavView");
    CHECK(sidebar.parts.back().name == "PaneRoot");

    CHECK(sheet.rules[1].selectors.size() == 2);
    const th::Selector& card = sheet.rules[1].selectors.at(0);
    CHECK(card.trigger == th::Trigger::Hover);
    CHECK(card.parts.back().name == "SquareLockupContent");
    const th::Selector& button = sheet.rules[1].selectors.at(1);
    CHECK(button.parts.front().name == "TransportBar");
    CHECK(button.parts.back().type == "Button");
    CHECK(button.parts.back().combinator == th::Combinator::Descendant);
}

TEST_CASE(Css_AClassWithSeveralFormsGivesOneSelectorEach) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(".page-top-spacer { height: 8 }\n");
    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1 && sheet.rules[0].selectors.size() == 7);  // five page layouts, one of them in two forms, and Apple's Settings
}

TEST_CASE(Css_ScrollbarStandsForBothScrollBarsOfEveryList) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(".scrollbar:hover { color: #888888 }\n");
    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1 && sheet.rules[0].selectors.size() == 2);
    CHECK(sheet.rules[0].selectors.at(0).parts.back().type == "ScrollBar");
    CHECK(sheet.rules[0].selectors.at(0).parts.back().name == "VerticalScrollBar");
    CHECK(sheet.rules[0].selectors.at(1).parts.back().name == "HorizontalScrollBar");
    CHECK(sheet.rules[0].selectors.at(1).trigger == th::Trigger::Hover);
}

// .artwork leaves out two named covers: those exclusions are the name's own business and add no weight, so the play
// bar's cover rule wins over .artwork wherever each is written (every theme's bar cover lost to it, 05/11).
TEST_CASE(Css_TheBarCoverBeatsArtworkWhicheverComesFirst) {
    th::Stylesheet sheet =
        th::ParseThemeStylesheet(".lcd-artwork-image { corner-radius: 27 }\n.artwork { corner-radius: 6 }\n");
    CHECK(sheet.problems.empty() && sheet.rules.size() == 2);
    th::Specificity bar = th::SpecificityOf(sheet.rules[0].selectors.at(0));
    th::Specificity artwork = th::SpecificityOf(sheet.rules[1].selectors.at(0));
    CHECK(bar > artwork);
    CHECK(artwork == th::SpecificityOf(Sel("ArtworkImage")));
    // Still excluded from what .artwork reaches, and a :not() written by hand still counts.
    CHECK(sheet.rules[1].selectors.at(0).parts.back().negations.size() == 2);
    CHECK(th::SpecificityOf(Sel("ArtworkImage:not(#A)")) > th::SpecificityOf(Sel("ArtworkImage")));
}

// Glass's light scheme drew dark text on panes tinted by the cover's dark colour (05/11): a theme gives each scheme its
// own rules with (prefers-color-scheme), which follows the scheme in use, not Windows.
TEST_CASE(Css_ColorSchemeMediaFollowsTheThemesScheme) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@media (prefers-color-scheme: light) and (max-width: 1200px) { Grid { margin: 1 } }\n"
        "@media (prefers-color-scheme: dark) { Grid { margin: 2 } }\n");
    CHECK(sheet.problems.empty() && sheet.rules.size() == 2);
    const th::MediaQuery& light = *sheet.rules[0].media;
    CHECK(light.dark == false && light.maxWidth == 1200);
    CHECK(light.MatchesScheme(false) && !light.MatchesScheme(true));
    CHECK(sheet.rules[1].media->MatchesScheme(true) && !sheet.rules[1].media->MatchesScheme(false));
    th::Stylesheet bySize = th::ParseThemeStylesheet("@media (max-width: 900px) { Grid { margin: 1 } }");
    CHECK(bySize.rules[0].media->MatchesScheme(true));
    CHECK(!th::ParseThemeStylesheet("@media (prefers-color-scheme: sepia) { Grid { margin: 1 } }").problems.empty());
}

TEST_CASE(Css_RefusesUnknownAndGluedClassesButKeepsFullTypeNames) {
    std::string problem;
    CHECK(!th::ExpandClasses(".nope", &problem));
    CHECK(problem.find(".nope") != std::string::npos);
    CHECK(!th::ExpandClasses("Grid.card", &problem));
    CHECK(problem.find("glued") != std::string::npos);
    CHECK(!th::ExpandClasses(".Sidebar", &problem));

    std::optional<std::vector<std::string>> full = th::ExpandClasses("Microsoft.UI.Xaml.Controls.Grid > .lcd");
    CHECK(full && full->size() == 1 && full->at(0).starts_with("Microsoft.UI.Xaml.Controls.Grid > NowPlayingControl"));

    th::Stylesheet sheet = th::ParseThemeStylesheet(".nope, Grid { margin: 1 }\nGrid#A { margin: 2 }\n");
    CHECK(sheet.problems.size() == 1);
    CHECK(sheet.rules.size() == 1);
}

TEST_CASE(Css_ImportBringsAReadyMadeLayoutAtItsPlace) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@import \"ampify:floating-panels\";\n@import url(ampify:bottom-bar);\n.sidebar { margin: 1 }\n");

    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() > 3);
    if (sheet.rules.size() < 3) return;
    CHECK(sheet.rules.front().origin == "ampify:floating-panels");
    CHECK(sheet.rules[sheet.rules.size() - 2].origin == "ampify:bottom-bar");
    CHECK(sheet.rules.back().origin.empty());  // the stylesheet's own rule comes last, so it wins at equal weight

    th::Stylesheet unknown =
        th::ParseThemeStylesheet("@import \"ampify:nope\";\n@import url(x.css);\nGrid { margin: 1 }\n");
    CHECK(unknown.problems.size() == 2);
    CHECK(!unknown.problems.empty() && unknown.problems[0].find("bottom-bar") != std::string::npos);
    CHECK(unknown.rules.size() == 1);
}

namespace {

// A table of names that is not Apple Music's: the parser reads whatever table it is given.
class OneZone final : public th::StylesheetNames {
public:
    std::optional<std::vector<std::string>> Expand(std::string_view selector, std::string*) const override {
        if (selector != ".zone") return std::vector<std::string>{std::string(selector)};
        return std::vector<std::string>{"Grid#Zone", "Border#Zone"};
    }
    std::optional<std::string> Layout(std::string_view name) const override {
        if (name != "demo") return std::nullopt;
        return std::string("Grid#Demo { margin: 2 }");
    }
    std::vector<std::string> LayoutNames() const override { return {"demo"}; }
};

}  // namespace

TEST_CASE(Css_TheParserReadsNamesFromTheTableItIsGiven) {
    th::Stylesheet sheet = th::ParseStylesheet("@import \"ampify:demo\";\n.zone { margin: 1 }\n", OneZone());

    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 2);
    if (sheet.rules.size() != 2) return;
    CHECK(sheet.rules[0].origin == "ampify:demo");
    CHECK(sheet.rules[1].selectors.size() == 2);
    CHECK(sheet.rules[1].selectors[0].parts[0].type == "Grid");
    CHECK(sheet.rules[1].selectors[1].text == ".zone");

    th::Stylesheet unknown = th::ParseStylesheet("@import \"ampify:floating-panels\";\n", OneZone());
    CHECK(unknown.problems.size() == 1);
    CHECK(!unknown.problems.empty() && unknown.problems[0].find("(demo)") != std::string::npos);
}

TEST_CASE(CssValues_SplitsOutsideBracketsAndQuotes) {
    CHECK(th::SplitTopLevel("a:url(b;c);\"d;e\";f", ';').size() == 3);
    CHECK(th::SplitArguments(" a , rgb(1, 2) ,b").size() == 3);
    CHECK(th::SplitArguments("a  b", ' ', true).size() == 2);
    CHECK(th::SplitWords("rgba(0, 0)").size() == 2);
    CHECK(th::Unquoted("'x'") == "x");
    CHECK(th::Unquoted("\"x'") == "\"x'");
    CHECK(th::ParseNumber("1.5").value_or(0) == 1.5);
    CHECK(!th::ParseNumber("12px"));
    CHECK(th::ClosingBracket("f(a(b)c)d", 1) == 7);
}

TEST_CASE(Builtins_EveryClassAndLayoutIsValid) {
    for (const std::string& name : th::ClassNames()) {
        std::optional<std::vector<std::string>> selectors = th::ClassSelectors(name);
        CHECK(selectors && !selectors->empty());
        if (!selectors) continue;
        for (const std::string& selector : *selectors) {
            std::string problem;
            CHECK(th::ParseSelector(selector, &problem));
            CHECK(problem.empty());
        }
    }
    for (const std::string& name : th::BuiltinStylesheetNames()) {
        th::Stylesheet sheet = th::ParseThemeStylesheet(*th::BuiltinStylesheet(name));
        CHECK(sheet.problems.empty());
        for (const th::Rule& rule : sheet.rules) {
            for (const th::Declaration& declaration : rule.declarations) {
                if (rule.root) CHECK(declaration.property.rfind("--", 0) == 0);
                else CHECK(th::FindProperty(declaration.property));
            }
        }
    }
}

TEST_CASE(Builtins_EveryClassAndLayoutIsDocumented) {
    auto read = [](const char* relative) {
        std::ifstream in(std::filesystem::path(AMPIFY_SOURCE_DIR) / relative, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    };
    std::string names = read("docs/themes/names.md");
    std::string layouts = read("docs/themes/layouts.md");
    CHECK(!names.empty() && !layouts.empty());
    std::string undocumented;  // the classes missing from names.md, kept to read in a debugger
    for (const std::string& name : th::ClassNames()) {
        if (names.find("`." + name + "`") == std::string::npos) undocumented += " ." + name;
    }
    CHECK(undocumented.empty());
    for (const std::string& name : th::BuiltinStylesheetNames()) CHECK(layouts.find("`ampify:" + name + "`") != std::string::npos);
}

TEST_CASE(Builtins_SidebarEntryIsAmpifysButtonsNotApplesFooter) {
    // NavigationView
    //   StackPanel#AMPIFY_SidebarHost
    //     NavigationViewItemSeparator#Separator   (Apple's own footer, index 2)
    //     Button#AMPIFY_marketplace_control-8     (index 3)
    std::vector<th::NodeInfo> nodes(4);
    nodes[0] = {1, "NavigationView", "", "", -1, 0};
    nodes[1] = {2, "StackPanel", "", "AMPIFY_SidebarHost", 0, 1};
    nodes[2] = {3, "NavigationViewItemSeparator", "", "Separator", 1, 2};
    nodes[3] = {4, "Button", "", "AMPIFY_marketplace_control-8", 1, 2};

    std::optional<std::vector<std::string>> selectors = th::ExpandClasses(".sidebar-entry");
    CHECK(selectors && selectors->size() == 1);
    if (!selectors || selectors->size() != 1) return;
    th::Selector entry = Sel(selectors->front().c_str());
    CHECK(th::Matches(entry, nodes, 3));
    CHECK(!th::Matches(entry, nodes, 2));
}

namespace {

// True when one of the class's selectors matches the node at index.
bool ClassReaches(const char* name, const std::vector<th::NodeInfo>& nodes, int index) {
    std::optional<std::vector<std::string>> selectors = th::ExpandClasses(name);
    if (!selectors) return false;
    for (const std::string& text : *selectors) {
        if (th::Matches(Sel(text.c_str()), nodes, index)) return true;
    }
    return false;
}

}  // namespace

TEST_CASE(Classes_TheAlbumHeaderReachesTheHeadersOfAlbumsPlaylistsAndEditorialPlaylists) {
    std::vector<th::NodeInfo> nodes(3);
    nodes[0] = {1, "Grid", "", "ContainerDetailHeaderLockupRegularContent", -1, 0};
    nodes[1] = {2, "Grid", "", "AlbumDetailHeaderLockupContent", -1, 0};
    nodes[2] = {3, "Grid", "", "PlaylistDetailHeaderLockupContent", -1, 0};

    CHECK(ClassReaches(".album-header", nodes, 0));
    CHECK(ClassReaches(".album-header", nodes, 1));
    CHECK(ClassReaches(".album-header", nodes, 2));
}

TEST_CASE(Builtins_SidebarSelectionIsOnlyTheSelectedItemsIndicator) {
    // NavigationView > NavigationViewItem > Rectangle#SelectionIndicator (index 2), and another rectangle (index 3)
    std::vector<th::NodeInfo> nodes(4);
    nodes[0] = {1, "NavigationView", "", "", -1, 0};
    nodes[1] = {2, "NavigationViewItem", "", "", 0, 1};
    nodes[2] = {3, "Rectangle", "", "SelectionIndicator", 1, 2};
    nodes[3] = {4, "Rectangle", "", "Other", 1, 2};
    CHECK(ClassReaches(".sidebar-selection", nodes, 2));
    CHECK(!ClassReaches(".sidebar-selection", nodes, 3));
}

TEST_CASE(Builtins_SearchSuggestionsIsThePopupNotItsBox) {
    // The suggestions are a Popup of their own (a root), with a list inside it
    std::vector<th::NodeInfo> nodes(2);
    nodes[0] = {1, "Popup", "", "SuggestionsPopup", -1, 0};
    nodes[1] = {2, "ListView", "", "SuggestionsList", 0, 1};
    CHECK(ClassReaches(".search-suggestions", nodes, 0));
    CHECK(!ClassReaches(".search-suggestions", nodes, 1));
}

TEST_CASE(Builtins_PosterCardIsTheEditorialTileAndItsFrameNotOtherTiles) {
    // Home's large editorial tile, as the live tree shows it: the item's HoverGrid#RootGrid, its artwork frame, and
    // the chin band under the text. A wide tile has a HoverGrid#RootGrid of its own, inside its TileControl.
    std::vector<th::NodeInfo> nodes(10);
    nodes[0] = {1, "ListViewItemPresenter", "", "Root", -1, 0};
    nodes[1] = {2, "HoverGrid", "", "RootGrid", 0, 1};
    nodes[2] = {3, "AspectRatioGrid", "", "", 1, 2};
    nodes[3] = {4, "ArtworkImage", "", "", 2, 3};
    nodes[4] = {5, "AspectRatioGrid", "", "AspectRatioGrid", 3, 4};
    nodes[5] = {6, "Grid", "", "BottomContent", 2, 3};
    nodes[6] = {7, "Border", "", "", 5, 4};
    nodes[7] = {8, "TileControl", "", "HorizontalLockupContent", -1, 0};
    nodes[8] = {9, "HoverGrid", "", "RootGrid", 7, 1};
    nodes[9] = {10, "Grid", "", "", 8, 2};
    CHECK(ClassReaches(".card-poster", nodes, 1));
    CHECK(ClassReaches(".card-poster", nodes, 2));
    CHECK(!ClassReaches(".card-poster", nodes, 4));
    CHECK(!ClassReaches(".card-poster", nodes, 6));
    CHECK(!ClassReaches(".card-poster", nodes, 8));
    CHECK(!ClassReaches(".card-poster", nodes, 9));
    CHECK(ClassReaches(".card-poster-chin", nodes, 6));
    CHECK(!ClassReaches(".card-poster-chin", nodes, 5));
    CHECK(!ClassReaches(".card-poster-chin", nodes, 1));
}

TEST_CASE(Builtins_CoverPlayButtonIsTheOverArtworkButtonNotTheAlbumOne) {
    std::vector<th::NodeInfo> nodes(4);
    nodes[0] = {1, "Grid", "", "", -1, 0};
    nodes[1] = {2, "Button", "", "PlayOverCoverArtButton", 0, 1};
    nodes[2] = {3, "Button", "", "PlayWithoutCoverArtButton", 0, 1};
    nodes[3] = {4, "Button", "", "PlayButtonElement", 0, 1};
    CHECK(ClassReaches(".cover-play-button", nodes, 1));
    CHECK(ClassReaches(".cover-play-button", nodes, 2));
    CHECK(!ClassReaches(".cover-play-button", nodes, 3));
}

// The search page lays its top results and its artists' and albums' tiles in the same tile control: only a top result
// is a box. An artist's round picture on a square would show the square's corners.
TEST_CASE(Builtins_SearchTopResultIsNotAnArtistOrAlbumTile) {
    std::vector<th::NodeInfo> nodes(11);
    nodes[0] = {1, "Frame", "", "SearchContentFrame", -1, 0};
    nodes[1] = {2, "TileControl", "", "", 0, 1};
    nodes[2] = {3, "HoverGrid", "", "RootGrid", 1, 2};
    nodes[3] = {4, "ContentPresenter", "", "", 2, 3};
    nodes[4] = {5, "Grid", "", "", 3, 4};
    nodes[5] = {6, "ArtworkImage", "", "TopSearchArtwork", 4, 5};
    nodes[6] = {7, "TileControl", "", "", 0, 1};
    nodes[7] = {8, "HoverGrid", "", "RootGrid", 6, 2};
    nodes[8] = {9, "ContentPresenter", "", "", 7, 3};
    nodes[9] = {10, "Grid", "", "", 8, 4};
    nodes[10] = {11, "ArtworkImage", "", "ArtworkHasImage", 9, 5};
    CHECK(ClassReaches(".search-top-result", nodes, 4));
    CHECK(!ClassReaches(".search-top-result", nodes, 9));
}

// Apple Music 1.1795 draws an album's Play as a CutoutButton; earlier versions as a Button. The name finds both.
TEST_CASE(Builtins_AlbumPlayButtonIsFoundAsAButtonAndAsACutoutButton) {
    std::vector<th::NodeInfo> nodes(4);
    nodes[0] = {1, "StackPanel", "", "", -1, 0};
    nodes[1] = {2, "Button", "", "PlayButtonElement", 0, 1};
    nodes[2] = {3, "CutoutButton", "", "PlayButtonElement", 0, 1};
    nodes[3] = {4, "Button", "", "ShuffleButtonElement", 0, 1};
    CHECK(ClassReaches(".album-play-button", nodes, 1));
    CHECK(ClassReaches(".album-play-button", nodes, 2));
    CHECK(!ClassReaches(".album-play-button", nodes, 3));
    CHECK(ClassReaches(".album-shuffle-button", nodes, 3));
}

TEST_CASE(Builtins_LcdExplicitBadgeIsTheIconBesideThePlayingTitleNotTheMoreButtonGlyph) {
    // Grid#TickerTapeGrid > Grid > StackPanel > {FontIcon (the E), Button#ActionButton > ContentPresenter > FontIcon}
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "Grid", "", "TickerTapeGrid", -1, 0};
    nodes[1] = {2, "Grid", "", "", 0, 1};
    nodes[2] = {3, "StackPanel", "", "", 1, 2};
    nodes[3] = {4, "FontIcon", "", "", 2, 3};
    nodes[4] = {5, "Button", "", "ActionButton", 2, 3};
    nodes[5] = {6, "FontIcon", "", "", 4, 4};
    CHECK(ClassReaches(".lcd-explicit-badge", nodes, 3));
    CHECK(!ClassReaches(".lcd-explicit-badge", nodes, 5));
    CHECK(!ClassReaches(".explicit-badge", nodes, 3));
}

TEST_CASE(Builtins_TrackRowCoversPlaylistAndAlbumRowsButNotSearchTiles) {
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "TracklistGrid", "", "RootGrid", -1, 0};
    nodes[1] = {2, "ListViewItemPresenter", "", "Root", -1, 0};
    nodes[2] = {3, "UserControl", "", "", 1, 1};
    nodes[3] = {4, "HoverGrid", "", "RootGrid", 2, 2};
    nodes[4] = {5, "TileControl", "", "", -1, 0};
    nodes[5] = {6, "HoverGrid", "", "RootGrid", 4, 1};
    CHECK(ClassReaches(".track-row", nodes, 0));
    CHECK(ClassReaches(".track-row", nodes, 3));
    CHECK(!ClassReaches(".track-row", nodes, 5));
}

TEST_CASE(Theme_ALayoutTakesTheThemesVariablesAndReportsUnderItsName) {
    MemoryFiles files;
    files.files["user.css"] = ":root { --gap: 12; --panel-background: #FF112233; }\n@import \"ampify:floating-panels\";\n";

    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());
    std::map<std::string, std::string> margins;
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.selector.text != ".sidebar" && assignment.selector.text != ".content") continue;
        CHECK(assignment.source == "ampify:floating-panels");
        if (assignment.property == "Margin") margins[assignment.selector.text] = assignment.value.text;
    }
    // XAML order: left, top, right, bottom. The sidebar reaches a gap into the page column, the pages start two gaps
    // into it: one gap between the panels, open or folded. They start a gap under the bar, which stands a gap down.
    CHECK(margins[".sidebar"] == "12,12,-12,12");
    CHECK(margins[".content"] == "24,88,12,12");
}

// At the top the bar is a panel of its own: aligned with the pages, ending before the window's buttons, and its
// columns let the bar's own background show across all of it.
TEST_CASE(Theme_FloatingPanelsPlacesTheTopBarLikeAPanel) {
    MemoryFiles files;
    files.files["user.css"] = ":root { --gap: 12; --bar-top-end: 160; }\n@import \"ampify:floating-panels\";\n";

    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());
    std::string barMargin;
    std::set<std::string> clearColumns;
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.source != "ampify:floating-panels") continue;
        if (assignment.selector.text == ".playbar" && assignment.property == "Margin") barMargin = assignment.value.text;
        if (assignment.property == "Background") clearColumns.insert(assignment.selector.text);
    }
    CHECK(barMargin == "24,12,160,0");
    CHECK(clearColumns.contains(".playbar-controls"));
    CHECK(clearColumns.contains(".now-playing"));
    CHECK(clearColumns.contains(".playbar-extras"));
}

namespace {

// The Margin floating-panels gives the elements whose selector ends with `tail`, keyed by the column's width (folded,
// open under the pointer and pinned alike).
std::string HeaderMargin(const char* compactPane, std::string_view tail) {
    MemoryFiles files;
    files.files["user.css"] =
        std::string(":root { --compact-pane: ") + compactPane + "; }\n@import \"ampify:floating-panels\";\n";
    th::Theme theme = Load(files);
    std::string margin;
    for (const th::Assignment& assignment : theme.assignments) {
        const std::string& text = assignment.selector.text;
        bool ends = text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
        if (ends && assignment.property == "Margin") margin = assignment.value.text;
    }
    return margin;
}

}  // namespace

TEST_CASE(Builtins_FoldedLogoSitsOnTheIconsAxisWhateverTheColumnWidth) {
    // Apple's header starts its content 15 in from the column's edge (its margin of 6 and a column of 9): a 22-wide
    // logo is centred on a 48 column at -2, on a 56 column at 2. XAML order: left, top, right, bottom.
    CHECK(HeaderMargin("48", "> Grid > Image") == "-2,4,0,0");
    CHECK(HeaderMargin("56", "> Grid > Image") == "2,4,0,0");
}

TEST_CASE(Builtins_FoldedMoreButtonSitsLevelWithTheLogo) {
    // The template copies the button's margin onto its root: the dots went where 2 down and 4 right put them, so the
    // button now takes 4 and 8 and the root none. XAML order: left, top, right, bottom.
    CHECK(HeaderMargin("48", "ContentControl#PaneHeaderContentBorder MenuButton#MoreButton") == "0,4,8,0");
}

TEST_CASE(Builtins_FoldedMoreButtonRootKeepsNoCopyOfTheButtonsMargin) {
    CHECK(HeaderMargin("48", "MenuButton#MoreButton > Grid#LayoutRoot") == "0,0,0,0");
}

TEST_CASE(Inspector_ReadsASavedTreeWithEachPlace) {
    std::optional<std::vector<th::NodeInfo>> nodes = th::ReadInspectorTree(R"({"version":1,"nodes":[
        {"index":0,"type":"Grid","fullType":"","name":"TransportBar","parent":-1,"depth":0},
        {"index":1,"type":"Grid","name":"","parent":0,"depth":1},
        {"index":2,"type":"Grid","name":"","parent":0,"depth":1},
        {"index":3,"type":"TextBlock","name":"Title","parent":2,"depth":2}]})");

    CHECK(nodes && nodes->size() == 4);
    if (!nodes || nodes->size() != 4) return;
    CHECK((*nodes)[2].position == 1 && (*nodes)[2].siblings == 2);
    CHECK((*nodes)[3].position == 0 && (*nodes)[3].siblings == 1);
    std::optional<th::Selector> second = th::ParseSelector("Grid#TransportBar > Grid:nth-child(2)");
    CHECK(second && th::Matches(*second, *nodes, 2) && !th::Matches(*second, *nodes, 1));

    std::string problem;
    CHECK(!th::ReadInspectorTree("{\"nodes\":[{\"type\":\"Grid\",\"parent\":3,\"depth\":0}]}", &problem));
    CHECK(problem.find("before its parent") != std::string::npos);
    CHECK(!th::ReadInspectorTree("[]", &problem));
}

TEST_CASE(Selector_MatchesTypesNamesAndCombinators) {
    // Page
    //   Grid#Bar
    //     TextBlock          (index 2)
    //   Grid                 (index 3)
    //     Border
    //       TextBlock        (index 5)
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "Page", "", "", -1, 0};
    nodes[1] = {2, "Grid", "", "Bar", 0, 1};
    nodes[2] = {3, "TextBlock", "", "", 1, 2};
    nodes[3] = {4, "Grid", "", "", 0, 1};
    nodes[4] = {5, "Border", "", "", 3, 2};
    nodes[5] = {6, "TextBlock", "", "", 4, 3};

    CHECK(th::Matches(Sel("TextBlock"), nodes, 2));
    CHECK(th::Matches(Sel("TextBlock"), nodes, 5));
    CHECK(!th::Matches(Sel("TextBlock"), nodes, 1));

    CHECK(th::Matches(Sel("Grid TextBlock"), nodes, 2));
    CHECK(th::Matches(Sel("Grid TextBlock"), nodes, 5));  // a descendant, through Border
    CHECK(!th::Matches(Sel("Grid > TextBlock"), nodes, 5));  // but not a direct child
    CHECK(th::Matches(Sel("Grid > TextBlock"), nodes, 2));

    CHECK(th::Matches(Sel("#Bar TextBlock"), nodes, 2));
    CHECK(!th::Matches(Sel("#Bar TextBlock"), nodes, 5));
    CHECK(th::Matches(Sel("Page > Grid > Border > TextBlock"), nodes, 5));
    CHECK(th::Matches(Sel("* > Border"), nodes, 4));
    CHECK(th::Matches(Sel("Grid Border > TextBlock"), nodes, 5));  // the descendant search must try every ancestor
}

TEST_CASE(Selector_StructuralPseudoClassesCountFromOne) {
    // Grid#Bar with three Grid children, the second holding a TextBlock.
    std::vector<th::NodeInfo> nodes(5);
    nodes[0] = {1, "Grid", "", "Bar", -1, 0};
    nodes[1] = {2, "Grid", "", "", 0, 1};
    nodes[2] = {3, "Grid", "", "", 0, 1};
    nodes[3] = {4, "TextBlock", "", "", 2, 2};
    nodes[4] = {5, "Grid", "", "", 0, 1};
    for (int i : {1, 2, 4}) nodes[i].siblings = 3;
    nodes[1].position = 0;
    nodes[2].position = 1;
    nodes[4].position = 2;
    nodes[3].position = 0;
    nodes[3].siblings = 1;

    CHECK(th::Matches(Sel("Grid#Bar > Grid:nth-child(2)"), nodes, 2));
    CHECK(!th::Matches(Sel("Grid#Bar > Grid:nth-child(2)"), nodes, 1));
    CHECK(th::Matches(Sel("Grid#Bar > Grid:first-child"), nodes, 1));
    CHECK(th::Matches(Sel("Grid#Bar > Grid:last-child"), nodes, 4));
    CHECK(!th::Matches(Sel("Grid#Bar > Grid:last-child"), nodes, 2));
    CHECK(th::Matches(Sel("Grid:nth-child(2) TextBlock:first-child:last-child"), nodes, 3));
    CHECK(th::SpecificityOf(Sel("Grid:nth-child(2)")) > th::SpecificityOf(Sel("Grid Grid")));
    CHECK(th::SpecificityOf(Sel("#Bar")) > th::SpecificityOf(Sel("Grid:nth-child(2)")));

    std::string problem;
    CHECK(!th::ParseSelector("Grid:nth-child(0)", &problem));
    CHECK(problem.find("counts from 1") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:nth-child(odd)", &problem));
    CHECK(!th::ParseSelector("Grid:nth-child", &problem));
    CHECK(th::ParseSelector("Grid:nth-child(3):hover", &problem));
}

TEST_CASE(Selector_PlayingMatchesTheRowOfTheSongPlaying) {
    // ListView > two rows, the second holding the song playing (the backend marks it and its parts inside the row).
    std::vector<th::NodeInfo> nodes(5);
    nodes[0] = {1, "ListView", "", "", -1, 0};
    nodes[1] = {2, "ListViewItemPresenter", "", "", 0, 1};
    nodes[2] = {3, "ListViewItemPresenter", "", "", 0, 1};
    nodes[3] = {4, "HoverGrid", "", "RootGrid", 2, 2};
    nodes[4] = {5, "HoverGrid", "", "RootGrid", 1, 2};
    nodes[2].playing = true;
    nodes[3].playing = true;

    CHECK(th::Matches(Sel("ListViewItemPresenter:playing"), nodes, 2));
    CHECK(!th::Matches(Sel("ListViewItemPresenter:playing"), nodes, 1));
    CHECK(th::Matches(Sel("HoverGrid#RootGrid:playing"), nodes, 3));
    CHECK(!th::Matches(Sel("HoverGrid#RootGrid:playing"), nodes, 4));
    CHECK(th::Matches(Sel("ListViewItemPresenter:not(:playing) HoverGrid"), nodes, 4));
    CHECK(th::Matches(Sel("ListViewItemPresenter:playing:hover"), nodes, 2));
    CHECK(th::SpecificityOf(Sel("HoverGrid:playing")) > th::SpecificityOf(Sel("Grid HoverGrid")));
}

TEST_CASE(Selector_MarkPlayingRowsStopsAtTheRow) {
    // Page > ListView > row > HoverGrid > Grid#NowPlayingIndicator (index 4); Page > Grid#NowPlayingIndicator (index 5).
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "Page", "", "", -1, 0};
    nodes[1] = {2, "ListView", "", "", 0, 1};
    nodes[2] = {3, "ListViewItemPresenter", "", "", 1, 2};
    nodes[3] = {4, "HoverGrid", "", "RootGrid", 2, 3};
    nodes[4] = {5, "Grid", "", "NowPlayingIndicator", 3, 4};
    nodes[5] = {6, "Grid", "", "NowPlayingIndicator", 0, 1};

    th::MarkPlayingRows(nodes, {4, 5, 99});
    CHECK(nodes[2].playing && nodes[3].playing);
    CHECK(!nodes[4].playing);  // the bars themselves are `.now-playing-indicator`
    CHECK(!nodes[0].playing && !nodes[1].playing);  // nothing above the row, and nothing for bars outside a list
    CHECK(!nodes[5].playing);
}

TEST_CASE(Selector_CheckedSelectedAndDisabledMatchTheControlsState) {
    // A ListView with a selected row (its item, then the presenter `.list-item` names), a switch on and a button off.
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "ListView", "", "", -1, 0};
    nodes[1] = {2, "ListViewItem", "", "", 0, 1};
    nodes[2] = {3, "ListViewItemPresenter", "", "", 1, 2};
    nodes[3] = {4, "ListViewItem", "", "", 0, 1};
    nodes[4] = {5, "ToggleSwitch", "", "", -1, 0};
    nodes[5] = {6, "Button", "", "Next", -1, 0};
    nodes[1].selected = true;
    nodes[4].checked = true;
    nodes[5].disabled = true;
    th::MarkSelectedPresenters(nodes);
    CHECK(nodes[2].selected);   // the presenter follows its item
    CHECK(!nodes[3].selected);

    CHECK(th::Matches(Sel("ListViewItemPresenter:selected"), nodes, 2));
    CHECK(!th::Matches(Sel("ListViewItem:selected"), nodes, 3));
    CHECK(th::Matches(Sel("ListViewItem:not(:selected)"), nodes, 3));
    CHECK(th::Matches(Sel("ToggleSwitch:checked"), nodes, 4));
    CHECK(th::Matches(Sel("Button#Next:disabled"), nodes, 5));
    CHECK(!th::Matches(Sel("ToggleSwitch:disabled"), nodes, 4));
    CHECK(th::Matches(Sel("ListViewItemPresenter:selected:hover"), nodes, 2));
    CHECK(th::SpecificityOf(Sel("Button:disabled")) > th::SpecificityOf(Sel("Grid Button")));

    CHECK(th::UsesControlStates(Sel("ListView ListViewItem:selected").parts));
    CHECK(th::UsesControlStates(Sel("Button:not(:disabled)").parts));
    CHECK(!th::UsesControlStates(Sel("ListViewItemPresenter:playing:hover").parts));
}

TEST_CASE(Selector_IdleMatchesOnlyWhileNothingIsInThePlayer) {
    std::vector<th::NodeInfo> nodes(2);
    nodes[0] = {1, "Grid", "", "TransportBar", -1, 0};
    nodes[1] = {2, "TextBlock", "", "CurrentTime", 0, 1};
    CHECK(!th::Matches(Sel("TextBlock#CurrentTime:idle"), nodes, 1));

    for (th::NodeInfo& node : nodes) node.idle = true;
    CHECK(th::Matches(Sel("TextBlock#CurrentTime:idle"), nodes, 1));
    CHECK(th::Matches(Sel("Grid:idle > TextBlock"), nodes, 1));
    CHECK(th::UsesControlStates(Sel("TextBlock:idle").parts));
    CHECK(th::SpecificityOf(Sel("TextBlock:idle")) > th::SpecificityOf(Sel("TextBlock")));
}

TEST_CASE(Selector_HasMatchesAnElementInsideAndNothingAboveOrBeside) {
    // A section holding a card, a section holding a header, and a card outside both.
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "StackPanel", "", "Section", -1, 0};
    nodes[1] = {2, "Grid", "", "Row", 0, 1};
    nodes[2] = {3, "HoverGrid", "", "Card", 1, 2};
    nodes[3] = {4, "StackPanel", "", "Section", -1, 0};
    nodes[4] = {5, "Grid", "", "Header", 3, 1};
    nodes[5] = {6, "HoverGrid", "", "Card", -1, 0};

    CHECK(th::Matches(Sel("StackPanel:has(HoverGrid#Card)"), nodes, 0));
    CHECK(!th::Matches(Sel("StackPanel:has(HoverGrid#Card)"), nodes, 3));  // the card after it is not inside
    CHECK(th::Matches(Sel("StackPanel:has(Grid#Row > HoverGrid)"), nodes, 0));
    CHECK(!th::Matches(Sel("StackPanel:has(> HoverGrid)"), nodes, 0));  // a grandchild, not a child
    CHECK(th::Matches(Sel("StackPanel:has(> Grid#Row)"), nodes, 0));
    // The first part stays inside: the section itself does not stand for StackPanel in the argument.
    CHECK(!th::Matches(Sel("StackPanel:has(StackPanel Grid)"), nodes, 0));
    CHECK(th::Matches(Sel("StackPanel:except(:has(Grid#Header))"), nodes, 0));
    CHECK(!th::Matches(Sel("StackPanel:except(:has(Grid#Header))"), nodes, 3));
    CHECK(th::SpecificityOf(Sel("StackPanel:has(#Card)")) > th::SpecificityOf(Sel("StackPanel")));
    CHECK(th::UsesControlStates(Sel("Grid:has(ListViewItem:selected)").parts));

    std::string problem;
    CHECK(!th::ParseSelector("Grid:has()", &problem));
    CHECK(!th::ParseSelector("Grid:has(Button:hover)", &problem));
    CHECK(!th::ParseSelector("Grid:has(Button", &problem));
}

TEST_CASE(Selector_AButtonWithItsDotLitIsChecked) {
    // Apple's repeat is a plain Button: its dot under the icon says it is on.
    std::vector<th::NodeInfo> nodes(5);
    nodes[0] = {1, "Button", "", "RepeatButton", -1, 0};
    nodes[1] = {2, "Grid", "", "", 0, 1};
    nodes[2] = {3, "Ellipse", "", "RepeatButtonDot", 1, 2};
    nodes[3] = {4, "Button", "", "Other", -1, 0};
    nodes[4] = {5, "Ellipse", "", "LoneDot", 3, 1};
    th::MarkCheckedByDot(nodes, {2, 4});
    CHECK(nodes[0].checked);
    CHECK(!nodes[3].checked);  // its dot names another button

    nodes[0].checked = false;
    th::MarkCheckedByDot(nodes, {});  // the dot cleared: off
    CHECK(!nodes[0].checked);
}

TEST_CASE(Selector_SpecificityOrdersNamesBeforeTypes) {
    CHECK(th::SpecificityOf(Sel("#Bar TextBlock")) > th::SpecificityOf(Sel("Grid > TextBlock > Border")));
    CHECK(th::SpecificityOf(Sel("Grid > TextBlock")) < th::SpecificityOf(Sel("Grid#A TextBlock")));
}

TEST_CASE(Selector_ReadsBeforeAndAfterOnTheLastPart) {
    th::Selector after = Sel("Grid#Bar::after");
    CHECK(after.pseudo == th::PseudoElement::After);
    CHECK(after.parts.size() == 1);
    CHECK(after.parts[0].name == "Bar");
    CHECK(Sel("Page > Grid::before").pseudo == th::PseudoElement::Before);
    CHECK(Sel("Grid:before").pseudo == th::PseudoElement::Before);  // the older one-colon form
    CHECK(Sel("Grid").pseudo == th::PseudoElement::None);

    std::string problem;
    CHECK(!th::ParseSelector("Grid::after > TextBlock", &problem));
    CHECK(problem.find("must end the selector") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:hover::after", &problem));
    CHECK(problem.find("::after") != std::string::npos);
    CHECK(!th::ParseSelector("Grid::marker", &problem));
    CHECK(problem.find("::marker") != std::string::npos);
}

TEST_CASE(Css_AClassTakesBeforeAndAfter) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(".playbar::after { content: none; }");
    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1);
    if (sheet.rules.size() != 1) return;
    CHECK(sheet.rules[0].selectors[0].pseudo == th::PseudoElement::After);
    CHECK(sheet.rules[0].selectors[0].parts.back().name == "TransportBar");
}

TEST_CASE(Selector_RejectsWhatItDoesNotKnow) {
    std::string problem;
    CHECK(!th::ParseSelector("Grid[Name=x]", &problem));
    CHECK(problem.find("is not supported") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:visited", &problem));
    CHECK(problem.find(":visited") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:hover:focus > TextBlock", &problem));
    CHECK(problem.find("only one of") != std::string::npos);
    CHECK(problem.find(":focus-within, :active and :current") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:visited", &problem));
    CHECK(problem.find("(:hover, :focus, :focus-within, :active, :current, :first-child") != std::string::npos);
    CHECK(problem.find(":checked, :selected, :disabled") != std::string::npos);
    CHECK(!th::ParseSelector("TextBlock >", &problem));
    CHECK(!th::ParseSelector("# ", &problem));
}

TEST_CASE(Properties_ConvertBrushesAndImages) {
    th::Palette palette;
    palette.Define("Accent", th::Argb{0xFF, 0xFA, 0x2D, 0x48});
    MemoryFiles files;
    files.files["images/bg.png"] = "PNG";

    CHECK(Converted("background", "#fa2d48", palette, files) == "#FFFA2D48");
    CHECK(Converted("background", "$accent", palette, files) == "#FFFA2D48");
    CHECK(Converted("background", "$Missing", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("background", "transparent", palette, files) == "#00FFFFFF");
    CHECK(Converted("background", "url(images/bg.png)", palette, files) == "C:/themes/test/images/bg.png");
    CHECK(Converted("background", "url(\"images/bg.png\")", palette, files) == "C:/themes/test/images/bg.png");
    CHECK(Converted("background", "url(images/missing.png)", palette, files).find("not found") != std::string::npos);
    CHECK(Converted("background", "url(../secret.png)", palette, files).find("not allowed") != std::string::npos);
    CHECK(Converted("background", "nonsense", palette, files).rfind("PROBLEM", 0) == 0);
}

// A theme names its files in UTF-8 and lies under the profile folder, which may hold any letter: the kernel opens the
// address it gets (file:///...) as UTF-8.
TEST_CASE(Properties_ImagesKeepFileAndFolderNamesBeyondAscii) {
    th::Palette palette;
    MemoryFiles files;
    files.files["images/배경.png"] = "PNG";
    CHECK(Converted("background", "url(images/배경.png)", palette, files) == "C:/themes/test/images/배경.png");

    ampify::test::ScratchDir scratch("theme-profile");
    const std::filesystem::path folder = scratch / ampify::Utf8ToPath("José 한글") / "themes" / "t";
    ampify::test::WriteFile(folder / ampify::Utf8ToPath("배경.png"), "PNG");
    th::FolderFiles onDisk(folder);
    CHECK(onDisk.Exists("배경.png"));
    CHECK(onDisk.Read("배경.png").value_or("") == "PNG");
    CHECK(std::filesystem::is_regular_file(ampify::Utf8ToPath(ampify::GenericPathToUtf8(folder) + "/배경.png")));
}

// A stylesheet saved in another encoding than UTF-8 (배 in code page 949): its file names name nothing on disk, and the
// theme thread, which nothing catches, must not throw on them.
TEST_CASE(Properties_AFileNameBeyondUtf8IsRefusedNotThrown) {
    th::Palette palette;
    MemoryFiles files;
    files.files["\xB9\xE8.png"] = "PNG";
    CHECK(Converted("background", "url(\xB9\xE8.png)", palette, files).find("not allowed") != std::string::npos);

    ampify::test::ScratchDir scratch("theme-encoding");
    th::FolderFiles onDisk(scratch.path());
    CHECK(!onDisk.Exists("\xB9\xE8.png"));
    CHECK(!onDisk.Read("caf\xE9.png"));
}

// Notepad's "UTF-16 LE" and PowerShell 5's `>`: none of the theme's rules were read.
TEST_CASE(Properties_AThemeFileSavedAsUtf16IsRead) {
    ampify::test::ScratchDir scratch("theme-utf16");
    std::string bytes = "\xFF\xFE";
    for (char letter : std::string_view("a { }\r\n")) (bytes += letter) += '\0';
    ampify::test::WriteFile(scratch.path() / "user.css", bytes);
    CHECK(th::FolderFiles(scratch.path()).Read("user.css").value_or("") == "a { }\r\n");
}

TEST_CASE(Properties_ContentIsAnImageOfTheThemeOrNone) {
    th::Palette palette;
    MemoryFiles files;
    files.files["images/dance.gif"] = "GIF89a";
    files.files["images/logo.svg"] = "<svg/>";

    CHECK(Converted("content", "url(\"images/dance.gif\")", palette, files) == "C:/themes/test/images/dance.gif");
    CHECK(Converted("content", "url(images/dance.gif) contain", palette, files) ==
          "C:/themes/test/images/dance.gif|Uniform");
    CHECK(Converted("content", "none", palette, files).empty());
    CHECK(Converted("content", "\"Hello\"", palette, files).find("text is not supported") != std::string::npos);
    CHECK(Converted("content", "url(../secret.gif)", palette, files).find("not allowed") != std::string::npos);
    CHECK(Converted("content", "url(https://example.com/a.gif)", palette, files).find("not allowed") !=
          std::string::npos);
    CHECK(Converted("content", "url(images/logo.svg)", palette, files).find("png, jpg, gif") != std::string::npos);
}

TEST_CASE(Properties_ContentCanBeTheSongsArtwork) {
    th::Palette palette;
    MemoryFiles files;

    CHECK(Converted("content", "artwork", palette, files) == std::string(th::kArtworkImage) + "|UniformToFill");
    CHECK(Converted("content", "artwork contain", palette, files) == std::string(th::kArtworkImage) + "|Uniform");
    CHECK(Converted("content", "artwork tiled", palette, files).find("cover, contain or fill") != std::string::npos);
    CHECK(Converted("content", "artworks", palette, files).find("text is not supported") != std::string::npos);
    CHECK(Converted("content", "fluids", palette, files).find("text is not supported") != std::string::npos);
}

TEST_CASE(Properties_ContentCanBeAFluidWithItsOwnLook) {
    th::Palette palette;
    palette.Define("Night", th::Argb{0xFF, 0x10, 0x20, 0x40});
    MemoryFiles files;
    const auto look = [&](std::string_view css) { return th::ReadFluidLook(Converted("content", css, palette, files)); };
    const auto refused = [&](std::string_view css, std::string_view why) {
        return Converted("content", css, palette, files).find(why) != std::string::npos;
    };

    CHECK(look("fluid") == th::FluidLook());
    CHECK(look("fluid( 30 )").blur == 30);
    const th::FluidLook set = look("fluid(Contour, speed 60, vortex 62.5 quality high colors $Night #F0A060 glide 0)");
    CHECK(set.style == th::FluidStyle::Contour && set.quality == th::FluidQuality::High);
    CHECK(set.speed == 60 && set.vortex == 62.5f && set.glide == 0 && set.bass == 100);
    CHECK(set.colours == std::vector<std::uint32_t>({0x102040, 0xF0A060}));
    CHECK(th::ReadFluidLook(th::WriteFluidLook(set)) == set);

    // Pasted whole into a setting, as Full-screen background puts it after its own options.
    CHECK(look("fluid(light 60 fluid(bloom speed 60))") == look("fluid(light 60 bloom speed 60)"));
    CHECK(look("fluid(light 60 fluid(30);)") == look("fluid(light 60 blur 30)"));
    CHECK(look("fluid(light 60 bloom speed 60;)") == look("fluid(light 60 bloom speed 60)"));

    CHECK(refused("fluid(light 60 30)", "does not know \"30\""));
    CHECK(refused("fluid(101)", "blur goes from 0 to 100"));
    CHECK(refused("fluid(speed)", "speed goes from 0 to 300"));
    CHECK(refused("fluid(speed fast)", "not \"fast\""));
    CHECK(refused("fluid(wobble 3)", "does not know \"wobble\""));
    CHECK(refused("fluid(quality ultra)", "low, medium or high"));
    CHECK(refused("fluid(colors #102040)", "from 2 to 8 colors"));
    CHECK(refused("fluid(colors #102040 $Nothing)", "$Nothing"));
}

TEST_CASE(Properties_ConvertLengthsAndThickness) {
    th::Palette palette;
    MemoryFiles files;

    CHECK(Converted("font-size", "18px", palette, files) == "18");
    CHECK(Converted("font-size", "1.5", palette, files) == "1.5");
    // Relative to the element's own size; the engine works out the pixels.
    CHECK(Converted("font-size", "120%", palette, files) == "120%");
    CHECK(Converted("font-size", "1.25em", palette, files) == "125%");
    CHECK(Converted("font-size", "0%", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("font-size", "1.2rem", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("font-size", "auto", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("font-size", "-4px", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("width", "50%", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(th::ScaleFontSize({th::ValueKind::Length, "120%"}, {th::ValueKind::Length, "14"})->text == "16.8");
    CHECK(!th::ScaleFontSize({th::ValueKind::Length, "120%"}, {th::ValueKind::Length, "NaN"}));

    // WinUI keeps numbers in single precision: what it reads back is still the value written.
    CHECK(th::SameValue({th::ValueKind::Length, "16.8"}, {th::ValueKind::Length, "16.799999237060547"}));
    CHECK(th::SameValue({th::ValueKind::Thickness, "8,4.1,8,4"}, {th::ValueKind::Thickness, "8,4.099999904632568,8,4"}));
    CHECK(th::SameValue({th::ValueKind::Blur, "9,0.3,0.3"}, {th::ValueKind::Blur, "9,0.30000001192092896,0.30000001192092896"}));
    CHECK(!th::SameValue({th::ValueKind::Blur, "9,0.3,0.3"}, {th::ValueKind::Blur, "9"}));
    CHECK(!th::SameValue({th::ValueKind::Length, "16.8"}, {th::ValueKind::Length, "16.9"}));
    CHECK(!th::SameValue({th::ValueKind::Thickness, "8,4,8,4"}, {th::ValueKind::Thickness, "8,4,8"}));
    CHECK(!th::SameValue({th::ValueKind::Color, "#FF000000"}, {th::ValueKind::Color, "#FF000001"}));
    // `auto` is written "NaN" and reads back as the platform spells NaN: still the value written, not written again.
    CHECK(th::SameValue({th::ValueKind::Length, "NaN"}, {th::ValueKind::Length, "-nan(ind)"}));
    CHECK(th::SameValue({th::ValueKind::Length, "NaN"}, {th::ValueKind::Length, "nan"}));
    CHECK(!th::SameValue({th::ValueKind::Length, "NaN"}, {th::ValueKind::Length, "520"}));
    CHECK(!th::SameValue({th::ValueKind::Length, "520"}, {th::ValueKind::Length, "-nan(ind)"}));
    CHECK(Converted("width", "auto", palette, files) == "NaN");
    CHECK(Converted("width", "wide", palette, files).rfind("PROBLEM", 0) == 0);

    // CSS order is top right bottom left; XAML order is left,top,right,bottom.
    CHECK(Converted("margin", "8", palette, files) == "8,8,8,8");
    CHECK(Converted("margin", "4 8", palette, files) == "8,4,8,4");
    CHECK(Converted("margin", "1 2 3", palette, files) == "2,1,2,3");
    CHECK(Converted("margin", "1 2 3 4", palette, files) == "4,1,2,3");
    CHECK(Converted("margin", "1 2 3 4 5", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("margin", "4px\t8px", palette, files) == "8,4,8,4");
    CHECK(Converted("padding", "1px\r\n    2px\r\n    3px", palette, files) == "2,1,2,3");

    // As in CSS, only a margin goes below zero: a template's Border refuses the rest, and WinUI then stops the app.
    CHECK(Converted("margin", "0 -12", palette, files) == "-12,0,-12,0");
    CHECK(Converted("padding", "0 0 0 -2", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("border-width", "-1", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("corner-radius", "8 -4", palette, files).rfind("PROBLEM", 0) == 0);
}

TEST_CASE(Properties_CornersShowInXamlOrder) {
    // Kept in the order of a thickness, bottom-left first; shown the way XAML writes a CornerRadius, top-left first.
    th::Palette palette;
    MemoryFiles files;
    std::string kept = Converted("corner-radius", "0 12 12 0", palette, files);
    CHECK(kept == "0,0,12,12");
    CHECK(th::ShownText("CornerRadius", {th::ValueKind::Thickness, kept}) == "0,12,12,0");
    CHECK(th::ShownText("CornerRadius", {th::ValueKind::Thickness, "8"}) == "8");
}

TEST_CASE(Properties_AcceptTheCssNamesThemesUseMost) {
    th::Palette palette;
    MemoryFiles files;

    // border-radius is what every Spicetify theme writes; it is corner-radius under another name.
    CHECK(th::FindProperty("border-radius") && th::FindProperty("border-radius")->xaml == "CornerRadius");
    CHECK(Converted("border-radius", "8px", palette, files) == Converted("corner-radius", "8px", palette, files));
    CHECK(Converted("min-width", "120px", palette, files) == "120");
    CHECK(Converted("max-height", "64", palette, files) == "64");
    CHECK(Converted("max-width", "none", palette, files) == "inf");
    CHECK(Converted("min-height", "none", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("min-width", "auto", palette, files) == "0");
    CHECK(th::FindProperty("min-height")->xaml == "MinHeight");
    CHECK(th::FindProperty("max-width")->xaml == "MaxWidth");
    // The width of the folded sidebar, for layouts that put margins around it.
    CHECK(th::FindProperty("compact-pane-length") && th::FindProperty("compact-pane-length")->xaml == "CompactPaneLength");
    CHECK(Converted("compact-pane-length", "60px", palette, files) == "60");
    // Apple's progress line sizes its track and shows its thumb from properties of its own.
    CHECK(th::FindProperty("track-height") && th::FindProperty("track-height")->xaml == "TrackHeight");
    CHECK(Converted("track-height", "4px", palette, files) == "4");
    CHECK(th::FindProperty("track-radius") && th::FindProperty("track-radius")->xaml == "TrackRectRadius");
    CHECK(Converted("track-radius", "2", palette, files) == "2");
    CHECK(th::FindProperty("thumb-visibility") && th::FindProperty("thumb-visibility")->xaml == "ThumbVisibility");
    CHECK(Converted("thumb-visibility", "visible", palette, files) == "Visible");
}

TEST_CASE(Properties_ConvertVisibilityNumbersAndText) {
    th::Palette palette;
    MemoryFiles files;

    CHECK(Converted("visibility", "collapsed", palette, files) == "Collapsed");
    CHECK(Converted("visibility", "hidden", palette, files) == "Collapsed");
    CHECK(Converted("visibility", "Visible", palette, files) == "Visible");
    CHECK(Converted("visibility", "maybe", palette, files).rfind("PROBLEM", 0) == 0);

    CHECK(Converted("opacity", "0.5", palette, files) == "0.5");
    CHECK(Converted("opacity", "1.5", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("font-weight", "bold", palette, files) == "700");
    CHECK(Converted("font-weight", "normal", palette, files) == "400");
    CHECK(Converted("font-weight", "600", palette, files) == "600");

    CHECK(Converted("font-family", "\"Segoe UI Variable\"", palette, files) == "Segoe UI Variable");
    CHECK(Converted("font-family", "Arial", palette, files) == "Arial");
}

TEST_CASE(Properties_TemplatesMustBeXaml) {
    th::Palette palette;
    MemoryFiles files;
    files.files["templates/button.xaml"] = "<ControlTemplate />";
    files.files["templates/plain.txt"] = "not xaml";

    th::ValueContext context{palette, files, "C:/themes/test"};
    const th::PropertySpec* spec = th::FindProperty("template");
    CHECK(spec != nullptr);
    if (!spec) return;

    th::Conversion good = th::ConvertValue(*spec, "url(templates/button.xaml)", context);
    CHECK(good.value.has_value());
    if (good.value) CHECK(good.value->kind == th::ValueKind::Template);

    CHECK(!th::ConvertValue(*spec, "url(templates/plain.txt)", context).value);
    CHECK(!th::ConvertValue(*spec, "url(templates/absent.xaml)", context).value);
}

TEST_CASE(Properties_FindsByCssNameWhateverTheCase) {
    CHECK(th::FindProperty("Background") != nullptr);
    CHECK(th::FindProperty("Background")->xaml == "Background");
    CHECK(th::FindProperty("color")->xaml == "Foreground");
    CHECK(th::FindProperty("unknown-property") == nullptr);
}

TEST_CASE(Xaml_ExtractsResourceKeys) {
    std::vector<std::string> keys = th::XamlKeys("<SolidColorBrush x:Key=\"A\"/><X x:Key='B'/><Y Key=\"no\"/>");
    CHECK(keys.size() == 2);
    if (keys.size() == 2) {
        CHECK(keys[0] == "A");
        CHECK(keys[1] == "B");
    }
    CHECK(th::XamlKeys("<X x:Key = \"A\"/><X x:Key\r\n=\t'B'/>") == std::vector<std::string>({"A", "B"}));
    CHECK(th::XamlKeys("<!-- <X x:Key=\"Old\"/> --><X x:Key=\"A\"/><!-- x:Key=\"Cut\"") == std::vector<std::string>({"A"}));
    // A comment's marks inside CDATA are text: they hide no key.
    CHECK(th::XamlKeys("<![CDATA[<!--]]><X x:Key=\"A\"/><![CDATA[-->]]>") == std::vector<std::string>({"A"}));
}

TEST_CASE(Theme_UsesTheRequestedSchemeAndFallsBack) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Base]\nAccent = FA2D48\n[Dark]\nAccent = 0A84FF\n";
    files.files["user.css"] = "Page { background: $accent; }\n";

    th::Theme dark = Load(files, {"dark", nullptr, {}});
    CHECK(dark.usable);
    CHECK(dark.scheme == "Dark");
    CHECK(dark.schemes.size() == 2);
    CHECK(dark.problems.empty());
    CHECK(OwnRules(dark) == 1);
    if (OwnRules(dark) == 1) CHECK(dark.assignments[0].value.text == "#FF0A84FF");
    if (!dark.resources.empty()) CHECK(dark.resources[0].value.text == "#FF0A84FF");

    th::Theme missing = Load(files, {"Light", nullptr, {}});
    CHECK(missing.scheme == "Base");  // falls back to the first scheme
    CHECK(!ProblemContaining(missing, "scheme \"Light\" not found").empty());
    if (OwnRules(missing) == 1) CHECK(missing.assignments[0].value.text == "#FFFA2D48");
}

TEST_CASE(Theme_LeavesOutTheByteOrderMarkOfItsResources) {
    MemoryFiles files;
    files.files["resources.xaml"] =
        "\xEF\xBB\xBF<ResourceDictionary><X x:Key=\"AccentFillColorDefaultBrush\"/></ResourceDictionary>";
    th::Theme theme = Load(files);
    CHECK(theme.usable);
    CHECK(theme.resourceDictionary.starts_with("<ResourceDictionary"));

    // Two dictionaries make one document: a mark inside it would be text.
    std::string merged = th::CombineDictionaries({theme.resourceDictionary, theme.resourceDictionary});
    CHECK(merged.find("\xEF\xBB\xBF") == std::string::npos);
}

TEST_CASE(Theme_RefusesResourcesOutsideTheAllowedList) {
    MemoryFiles files;
    files.files["resources.xaml"] =
        "<ResourceDictionary xmlns=\"x\"><SolidColorBrush x:Key=\"AccentBrush\"/>"
        "<SolidColorBrush x:Key=\"Secret\"/></ResourceDictionary>";

    std::set<std::string> onlyAccent{"AccentBrush"};
    th::Theme refused = Load(files, {"", &onlyAccent, {}});
    CHECK(!refused.usable);
    CHECK(refused.resourceDictionary.empty());
    CHECK(!ProblemContaining(refused, "Secret").empty());

    std::set<std::string> both{"AccentBrush", "Secret"};
    th::Theme accepted = Load(files, {"", &both, {}});
    CHECK(accepted.usable);
    CHECK(!accepted.resourceDictionary.empty());

    // Without resource-keys.txt the known colour keys are the list: neither AccentBrush nor Secret is one of them.
    th::Theme byKnownKeys = Load(files, {"", nullptr, {}});
    CHECK(!byKnownKeys.usable);
    CHECK(!ProblemContaining(byKnownKeys, "\"AccentBrush\" is not in the allowed list").empty());
}

const th::Assignment* AssignmentFor(const th::Theme& theme, std::string_view selector, std::string_view property) {
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.selector.text == selector && assignment.property == property) return &assignment;
    }
    return nullptr;
}

std::string ResourceValue(const th::Theme& theme, std::string_view key) {
    for (const th::ResourceOverride& resource : theme.resources) {
        if (resource.key == key) return resource.value.text;
    }
    return "ABSENT";
}

TEST_CASE(Spicetify_ColorIniPaintsAppleMusicAsIs) {
    MemoryFiles files;
    files.files["color.ini"] =
        "[Nord]\nmain = 2E3440\nsidebar = 3B4252\nplayer = 434C5E\ntext = ECEFF4\nsubtext = D8DEE9\n"
        "button = 88C0D0\naccent = BF616A\n\n[Snow]\nmain = ECEFF4\ntext = 2E3440\n";
    files.files["user.css"] = "Grid#Bar { background: var(--spice-accent); color: $button; }\n";

    th::Theme theme = Load(files);
    CHECK(theme.usable);
    CHECK(theme.scheme == "Nord");
    CHECK(theme.problems.empty());
    CHECK(theme.dark.has_value() && *theme.dark);

    // The app brushes that play the part of each key, and no resource named after a Spicetify key.
    CHECK(ResourceValue(theme, "TextFillColorPrimaryBrush") == "#FFECEFF4");
    CHECK(ResourceValue(theme, "TextFillColorSecondaryBrush") == "#FFD8DEE9");
    CHECK(ResourceValue(theme, "SolidBackgroundFillColorBaseBrush") == "#FF2E3440");
    CHECK(ResourceValue(theme, "AccentFillColorDefaultBrush") == "#FF88C0D0");
    CHECK(ResourceValue(theme, "main") == "ABSENT");
    CHECK(ResourceValue(theme, "accent") == "ABSENT");

    // Apple Music's own elements, on the layer under user.css.
    const th::Assignment* sidebar = AssignmentFor(theme, ".sidebar", "Background");
    CHECK(sidebar && sidebar->value.text == "#FF3B4252" && sidebar->layer == -1);
    const th::Assignment* lyrics = AssignmentFor(theme, ".lyrics-panel", "Background");
    CHECK(lyrics && lyrics->value.text == "#FF3B4252" && lyrics->layer == -1);
    const th::Assignment* player = AssignmentFor(theme, "BackDrop", "Background");
    CHECK(player && player->value.text == "#FF434C5E");
    const th::Assignment* own = AssignmentFor(theme, "Grid#Bar", "Background");
    CHECK(own && own->value.text == "#FFBF616A" && own->layer == 0);

    th::Theme snow = Load(files, {"Snow", nullptr, {}});
    CHECK(snow.dark.has_value() && !*snow.dark);
    CHECK(AssignmentFor(snow, ".sidebar", "Background") == nullptr);  // no sidebar key: Apple Music's own
}

TEST_CASE(Theme_TextOnALightAccentTurnsDark) {
    MemoryFiles files;
    files.files["colors.ini"] =
        "[Cyan]\nAccentFillColorDefaultBrush = 4FD1FF\n\n"
        "[Blue]\nAccentFillColorDefaultBrush = 2F6FEB\n\n"
        "[Own]\nAccentFillColorDefaultBrush = 4FD1FF\nTextOnAccentFillColorPrimaryBrush = 112233\n";

    // White on a light cyan reads at 1.8:1: the text on the accent goes dark, as in Fluent's dark mode.
    th::Theme cyan = Load(files, {"Cyan", nullptr, {}});
    CHECK(ResourceValue(cyan, "TextOnAccentFillColorPrimaryBrush") == "#FF000000");
    CHECK(ResourceValue(cyan, "TextOnAccentFillColorSecondaryBrush") == "#B3000000");

    // On a blue white reads on, Apple Music's own white stays.
    th::Theme blue = Load(files, {"Blue", nullptr, {}});
    CHECK(ResourceValue(blue, "TextOnAccentFillColorPrimaryBrush") == "ABSENT");

    // A theme that names the colour keeps it.
    th::Theme own = Load(files, {"Own", nullptr, {}});
    CHECK(ResourceValue(own, "TextOnAccentFillColorPrimaryBrush") == "#FF112233");

    // A Spicetify button colour counts as the accent.
    files.files["colors.ini"] = "[Green]\nbutton = 1ED760\n";
    th::Theme green = Load(files);
    CHECK(ResourceValue(green, "TextOnAccentFillColorPrimaryBrush") == "#FF000000");

    // A colour the theme's resources.xaml gives stays its own.
    files.files["resources.xaml"] =
        "<ResourceDictionary><SolidColorBrush x:Key=\"TextOnAccentFillColorPrimaryBrush\"/></ResourceDictionary>";
    th::Theme dictionary = Load(files);
    CHECK(ResourceValue(dictionary, "TextOnAccentFillColorPrimaryBrush") == "ABSENT");
}

TEST_CASE(Theme_HoverAndPressedAccentsFollowTheAccent) {
    MemoryFiles files;
    files.files["colors.ini"] =
        "[Only]\nAccentFillColorDefaultBrush = 0A84FF\n\n"
        "[Hover]\nAccentFillColorDefaultBrush = 0A84FF\nAccentFillColorSecondaryBrush = 112233\n";

    // Fluent's accent under the pointer and while pressed: the accent at 90% and 80%.
    th::Theme only = Load(files, {"Only", nullptr, {}});
    CHECK(ResourceValue(only, "AccentFillColorSecondaryBrush") == "#E60A84FF");
    CHECK(ResourceValue(only, "AccentFillColorTertiaryBrush") == "#CC0A84FF");

    // A state the theme names stays its own; the other one still follows the accent.
    th::Theme hover = Load(files, {"Hover", nullptr, {}});
    CHECK(ResourceValue(hover, "AccentFillColorSecondaryBrush") == "#FF112233");
    CHECK(ResourceValue(hover, "AccentFillColorTertiaryBrush") == "#CC0A84FF");

    // A key the theme's resources.xaml defines is left to it.
    files.files["resources.xaml"] =
        "<ResourceDictionary><SolidColorBrush x:Key=\"AccentFillColorTertiaryBrush\"/></ResourceDictionary>";
    std::set<std::string> allowed{"AccentFillColorTertiaryBrush"};
    th::Theme dictionary = Load(files, {"Only", &allowed, {}});
    CHECK(ResourceValue(dictionary, "AccentFillColorSecondaryBrush") == "#E60A84FF");
    CHECK(ResourceValue(dictionary, "AccentFillColorTertiaryBrush") == "ABSENT");
}

TEST_CASE(Theme_ControlsFollowTheAccent) {
    MemoryFiles files;
    files.files["colors.ini"] =
        "[Only]\nAccentFillColorDefaultBrush = 0A84FF\nAccentTextFillColorPrimaryBrush = 99CCFF\n\n"
        "[Own]\nAccentFillColorDefaultBrush = 0A84FF\nToggleSwitchFillOn = 112233\n";

    // WinUI's toggles, sliders, check boxes and links read their own keys, set from Apple Music's accent once: they
    // follow the theme's.
    th::Theme only = Load(files, {"Only", nullptr, {}});
    CHECK(ResourceValue(only, "ToggleSwitchFillOn") == "#FF0A84FF");
    CHECK(ResourceValue(only, "ToggleSwitchFillOnPointerOver") == "#E60A84FF");
    CHECK(ResourceValue(only, "SliderTrackValueFill") == "#FF0A84FF");
    CHECK(ResourceValue(only, "SliderThumbBackgroundPressed") == "#CC0A84FF");
    CHECK(ResourceValue(only, "CheckBoxCheckBackgroundFillChecked") == "#FF0A84FF");
    CHECK(ResourceValue(only, "HyperlinkButtonForeground") == "#FF99CCFF");
    CHECK(ResourceValue(only, "HyperlinkButtonForegroundPointerOver") == "#E699CCFF");
    CHECK(ResourceValue(only, "SystemControlHyperlinkTextBrush") == "#FF99CCFF");
    CHECK(ResourceValue(only, "ListViewItemSelectionIndicatorBrush") == "#FF0A84FF");
    CHECK(ResourceValue(only, "AccentFillColorDisabledBrush") == "#590A84FF");
    CHECK(ResourceValue(only, "AccentButtonBackgroundDisabled") == "#590A84FF");
    CHECK(ResourceValue(only, "ToggleSwitchFillOnDisabled") == "#590A84FF");  // the Marketplace's, while it works
    CHECK(ResourceValue(only, "CheckBoxCheckBackgroundFillCheckedDisabled") == "#590A84FF");
    CHECK(ResourceValue(only, "NavigationViewSelectionIndicatorForeground") == "#FF0A84FF");
    CHECK(ResourceValue(only, "ButtonAccentTextFillColorPrimaryBrush") == "#FF99CCFF");
    CHECK(ResourceValue(only, "TextControlBorderBrushFocused") == "#FF0A84FF");  // the search box's focus line

    // A key the theme names stays its own.
    th::Theme own = Load(files, {"Own", nullptr, {}});
    CHECK(ResourceValue(own, "ToggleSwitchFillOn") == "#FF112233");
    CHECK(ResourceValue(own, "SliderTrackValueFill") == "#FF0A84FF");
    CHECK(ResourceValue(own, "HyperlinkButtonForeground") == "#FF0A84FF");  // no accent text colour: the accent
}

TEST_CASE(Theme_SelectedRowsFollowTheTheme) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Accent]\nAccentFillColorDefaultBrush = 0A84FF\n\n"
                                "[Spice]\nbutton = 0A84FF\nselected-row = 1E2F4A\n\n"
                                "[Own]\nAccentFillColorDefaultBrush = 0A84FF\nListViewItemBackgroundSelected = 112233\n";

    // Without a colour of their own, the selected rows and cards take a veil of the accent instead of Apple's grey.
    th::Theme accent = Load(files, {"Accent", nullptr, {}});
    CHECK(ResourceValue(accent, "ListViewItemBackgroundSelected") == "#330A84FF");
    CHECK(ResourceValue(accent, "ListViewItemBackgroundSelectedPointerOver") == "#440A84FF");
    CHECK(ResourceValue(accent, "GridViewItemBackgroundSelectedPressed") == "#550A84FF");

    // Spicetify's selected-row says it outright.
    th::Theme spice = Load(files, {"Spice", nullptr, {}});
    CHECK(ResourceValue(spice, "ListViewItemBackgroundSelected") == "#FF1E2F4A");
    CHECK(ResourceValue(spice, "GridViewItemBackgroundSelectedPointerOver") == "#FF1E2F4A");

    // A key the theme names stays its own.
    th::Theme own = Load(files, {"Own", nullptr, {}});
    CHECK(ResourceValue(own, "ListViewItemBackgroundSelected") == "#FF112233");
    CHECK(ResourceValue(own, "ListViewItemBackgroundSelectedPointerOver") == "#440A84FF");
}

TEST_CASE(Theme_AcrylicSurfacesTakeTheCardColour) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Solid]\nCardBackgroundFillColorDefaultBrush = 141B2E\n\n"
                                "[Clear]\nCardBackgroundFillColorDefaultBrush = 80141B2E\n";

    // Ampify's panels and WinUI's flyouts lie over the page in Fluent's grey acrylic: an opaque card colour takes over.
    th::Theme solid = Load(files, {"Solid", nullptr, {}});
    CHECK(ResourceValue(solid, "AcrylicInAppFillColorDefaultBrush") == "#FF141B2E");
    CHECK(ResourceValue(solid, "AcrylicBackgroundFillColorDefaultBrush") == "#FF141B2E");

    // A see-through card would let the page show through a surface that lies over it.
    th::Theme clear = Load(files, {"Clear", nullptr, {}});
    CHECK(ResourceValue(clear, "AcrylicInAppFillColorDefaultBrush") == "ABSENT");
}

TEST_CASE(Theme_RaisedSurfacesTakeTheThemesLightestSurface) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Dark]\nApplicationPageBackgroundThemeBrush = 1A1B26\n"
                                "CardBackgroundFillColorDefaultBrush = 292E42\nControlFillColorDefaultBrush = 3B4261\n\n"
                                "[Light]\nApplicationPageBackgroundThemeBrush = EFF1F5\n"
                                "CardBackgroundFillColorDefaultBrush = CCD0DA\nControlFillColorDefaultBrush = BCC0CC\n\n"
                                "[Veil]\nApplicationPageBackgroundThemeBrush = 000000\n"
                                "CardBackgroundFillColorDefaultBrush = 33FFFFFF\n\n"
                                "[Clear]\nApplicationPageBackgroundThemeBrush = 80000000\n";

    for (const char* key : {"ControlSolidFillColorDefaultBrush", "SolidBackgroundFillColorQuinaryBrush"}) {
        CHECK(ResourceValue(Load(files, {"Dark", nullptr, {}}), key) == "#FF3B4261");
        CHECK(ResourceValue(Load(files, {"Light", nullptr, {}}), key) == "#FFEFF1F5");
        CHECK(ResourceValue(Load(files, {"Veil", nullptr, {}}), key) == "#FF333333");  // laid over the page: solid
        CHECK(ResourceValue(Load(files, {"Clear", nullptr, {}}), key) == "ABSENT");
    }
}

TEST_CASE(Theme_DialogsTakeThePageAndCardColours) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Solid]\nSolidBackgroundFillColorBaseBrush = 0A0F1C\n"
                                "CardBackgroundFillColorDefaultBrush = 141B2E\n\n"
                                "[Veil]\nSolidBackgroundFillColorBaseBrush = 0A0F1C\n"
                                "CardBackgroundFillColorDefaultBrush = 0DFFFFFF\n\n"
                                "[Clear]\nSolidBackgroundFillColorBaseBrush = 800A0F1C\n\n"
                                "[Own]\nSolidBackgroundFillColorBaseBrush = 0A0F1C\nContentDialogBackground = 112233\n";

    // Every dialog kept Apple Music's grey over a blue page.
    th::Theme solid = Load(files, {"Solid", nullptr, {}});
    CHECK(ResourceValue(solid, "ContentDialogBackground") == "#FF0A0F1C");
    CHECK(ResourceValue(solid, "ContentDialogTopOverlay") == "#FF141B2E");

    // A see-through card leaves WinUI's veil, and a see-through page would show the window through the dialog.
    th::Theme veil = Load(files, {"Veil", nullptr, {}});
    CHECK(ResourceValue(veil, "ContentDialogBackground") == "#FF0A0F1C");
    CHECK(ResourceValue(veil, "ContentDialogTopOverlay") == "ABSENT");
    CHECK(ResourceValue(Load(files, {"Clear", nullptr, {}}), "ContentDialogBackground") == "ABSENT");
    CHECK(ResourceValue(Load(files, {"Own", nullptr, {}}), "ContentDialogBackground") == "#FF112233");
}

TEST_CASE(Theme_PageHeaderFrostTakesThePageColour) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Black]\nApplicationPageBackgroundThemeBrush = 000000\n\n"
                                "[Own]\nApplicationPageBackgroundThemeBrush = 000000\nContentAreaBackgroundBrush = 101010\n\n"
                                "[None]\nAccentFillColorDefaultBrush = 0A84FF\n";

    // A page header's frost is tinted by ContentAreaBackgroundBrush from its first frame, before a pass hides it:
    // in Apple Music's grey, it flashed over a black page at each album or playlist.
    th::Theme black = Load(files, {"Black", nullptr, {}});
    CHECK(ResourceValue(black, "ContentAreaBackgroundBrush") == "#FF000000");

    // A key the theme names stays its own; a scheme without a page colour leaves Apple's.
    th::Theme own = Load(files, {"Own", nullptr, {}});
    CHECK(ResourceValue(own, "ContentAreaBackgroundBrush") == "#FF101010");
    th::Theme none = Load(files, {"None", nullptr, {}});
    CHECK(ResourceValue(none, "ContentAreaBackgroundBrush") == "ABSENT");
}

namespace {
std::string Assigned(const th::Theme& theme, std::string_view selector, std::string_view property) {
    std::string value = "ABSENT";
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.selector.text == selector && assignment.property == property) {
            value = assignment.revert ? "REVERT" : assignment.value.text;
        }
    }
    return value;
}
std::string ScrubberMargin(const th::Theme& theme) { return Assigned(theme, ".scrubber", "Margin"); }
}  // namespace

TEST_CASE(Theme_FloatingLyricsPaneShrinksInsteadOfClippingItsRightEdge) {
    // Apple gives the pane a fixed width: a margin around it cut the queue's durations and its autoplay button.
    MemoryFiles files;
    files.files["user.css"] = "@import \"ampify:floating-panels\";\n";
    th::Theme theme = Load(files);
    CHECK(Assigned(theme, ".lyrics-panel", "Width") == "NaN");
    // The SplitView's template places its pane: an alignment there made WinUI's layout loop over the lyrics.
    CHECK(Assigned(theme, ".lyrics-panel", "HorizontalAlignment") == "ABSENT");
}

TEST_CASE(Theme_FloatingSidebarPaneCastsNoShadowFromApplesRectangle) {
    // NavigationView shadows its open pane from a bare rectangle at the window's edge, which a panel moved a gap in
    // and rounded does not fill: a square frame of shadow showed inside its right edge.
    MemoryFiles files;
    files.files["user.css"] = "@import \"ampify:floating-panels\";\n";
    th::Theme theme = Load(files);
    CHECK(Assigned(theme, "Grid#ShadowCaster", "Visibility") == "Collapsed");
}

TEST_CASE(Pane_FoundOnlyUnderTheSplitViewThatPlacesIt) {
    std::vector<th::NodeInfo> nodes(5);
    nodes[0] = {1, "SplitView", "", "ContentSplitView", -1, 0};
    nodes[1] = {2, "Grid", "", "", 0, 1};
    nodes[2] = {3, "Grid", "", "PaneRoot", 1, 2};
    nodes[3] = {4, "Grid", "", "PaneRoot", -1, 0};  // a grid of the same name elsewhere
    nodes[4] = {5, "Grid", "", "PaneRoot", 2, 3};   // one level too deep

    CHECK(th::PaneOwner(nodes, 2) == 0);
    CHECK(th::PaneOwner(nodes, 3) == -1);
    CHECK(th::PaneOwner(nodes, 4) == -1);
    CHECK(th::PaneOwner(nodes, 1) == -1);
}

TEST_CASE(Pane_SidebarLayersAreThePaneItsBorderAndItsColumn) {
    std::vector<th::NodeInfo> nodes(7);
    nodes[0] = {1, "SplitView", "", "RootSplitView", -1, 0};
    nodes[1] = {2, "Grid", "", "", 0, 1};
    nodes[2] = {3, "Grid", "", "PaneRoot", 1, 2};
    nodes[3] = {4, "Border", "", "", 2, 3};
    nodes[4] = {5, "Grid", "", "PaneContentGrid", 3, 4};
    nodes[5] = {6, "Grid", "", "PaneHeaderGrid", 4, 5};  // inside the column: drawn over its opaque fill
    nodes[6] = {7, "Grid", "", "", 1, 2};

    CHECK(th::SidebarPaneLayer(nodes, 2) && th::SidebarPaneLayer(nodes, 3) && th::SidebarPaneLayer(nodes, 4));
    CHECK(!th::SidebarPaneLayer(nodes, 5) && !th::SidebarPaneLayer(nodes, 6));
    CHECK(!th::SidebarPaneLayer(nodes, 0) && !th::SidebarPaneLayer(nodes, 1));
    nodes[0].name = "ContentSplitView";  // the lyrics pane is not the sidebar
    CHECK(!th::SidebarPaneLayer(nodes, 2) && !th::SidebarPaneLayer(nodes, 4));
}

TEST_CASE(Engine_KeepsTheSidebarPaneOpaqueWhileItStandsOverThePages) {
    // Cinema dims its sidebar until the pointer comes over it: pinned open over the pages in a narrow window, the
    // pages showed through the dimmed pane, its entries under the page's titles and tiles.
    MemoryFiles files;
    files.files["user.css"] = ".sidebar { opacity: 0.5; }\n.sidebar-column { opacity: 0.8; }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    th::Value opaque{th::ValueKind::Number, "1"};
    tree.Add(-1, "NavigationView", "NavView");
    tree.Add(0, "Grid", "RootGrid");
    tree.Add(1, "Grid", "");
    tree.Add(2, "SplitView", "RootSplitView");
    tree.Add(3, "Grid", "");
    th::NodeId pane = tree.Add(4, "Grid", "PaneRoot", {{"Opacity", opaque}});
    tree.Add(5, "Border", "");
    th::NodeId column = tree.Add(6, "Grid", "PaneContentGrid", {{"Opacity", opaque}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    tree.size = th::ViewSize{1200, 800, false};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(pane, "Opacity").text == "0.5");
    CHECK(tree.Shown(column, "Opacity").text == "0.8");
    CHECK(tree.watchedOverPages);  // the backend asks for a pass when the pane opens over the pages or leaves them

    tree.size->sidebarOverPages = true;
    engine.Apply(theme, tree);
    CHECK(tree.Shown(pane, "Opacity").text == "1");
    CHECK(tree.Shown(column, "Opacity").text == "1");

    tree.size->sidebarOverPages = false;
    engine.Apply(theme, tree);
    CHECK(tree.Shown(pane, "Opacity").text == "0.5");

    MemoryFiles plain;
    plain.files["user.css"] = ".sidebar { background: #FF101010; }\n";
    engine.Apply(Load(plain), tree);
    CHECK(!tree.watchedOverPages);  // no opacity on the pane: opening it costs no pass
}

TEST_CASE(Pane_FitsItsOpenLengthLessItsSideMargins) {
    CHECK(th::FittedPaneWidth("360", "0,64,14,98") == 346.0);
    CHECK(th::FittedPaneWidth("360", "8,0,8,0") == 344.0);
    CHECK(th::FittedPaneWidth("10", "8,0,8,0") == 0.0);  // never a negative width
    CHECK(!th::FittedPaneWidth("360", "0,64"));
    CHECK(!th::FittedPaneWidth("360", "a,b,c,d"));
    CHECK(!th::FittedPaneWidth("NaN?", "0,0,0,0"));
    CHECK(!th::FittedPaneWidth("inf", "0,0,0,0"));  // a number, but not a width
    CHECK(!th::FittedPaneWidth("360", "0,nan,0,0"));
    CHECK(th::TemplatePlacesPane("HorizontalAlignment") && th::TemplatePlacesPane("Grid.ColumnSpan"));
    CHECK(!th::TemplatePlacesPane("Margin") && !th::TemplatePlacesPane("Width"));
}

TEST_CASE(Pane_HoldsItsContentWithinTheCornersInsideItsBorder) {
    auto same = [](const th::CornerEllipse& corner, double x, double y) { return corner.x == x && corner.y == y; };
    std::array<th::CornerEllipse, 4> even = th::InnerCorners({24, 24, 24, 24}, {1.5, 1.5, 1.5, 1.5});
    for (const th::CornerEllipse& corner : even) CHECK(same(corner, 22.5, 22.5));

    // Top left, top right, bottom right, bottom left; each corner less the side and the top or bottom border it meets.
    std::array<th::CornerEllipse, 4> uneven = th::InnerCorners({10, 0, 4, 30}, {2, 3, 6, 1});
    CHECK(same(uneven[0], 8, 7));
    CHECK(same(uneven[1], 0, 0));  // never below 0
    CHECK(same(uneven[2], 0, 3));
    CHECK(same(uneven[3], 28, 29));
    CHECK(!th::Rounded(th::InnerCorners({0, 0, 0, 0}, {0, 0, 0, 0})));
    CHECK(!th::Rounded(th::InnerCorners({2, 2, 2, 2}, {2, 2, 2, 2})));
    CHECK(th::Rounded(uneven));
}

TEST_CASE(Engine_WindowInsetsHoldAnElementFromTheWindowEdgesWhereverItsColumnStands) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#TransportBar { margin: 0 -4 8 -282; window-inset-left: 8; window-inset-right: 12; }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    tree.Add(-1, "Grid", "Root");
    th::NodeId column = tree.Add(0, "Grid", "ContentRoot");
    th::NodeId bar = tree.Add(1, "Grid", "TransportBar", {{"Margin", {th::ValueKind::Thickness, "0,0,0,0"}}});
    tree.size = th::ViewSize{2000, 1000};
    tree.boxes[column] = th::NodeBox{298, 0, 1702, 1000};  // the sidebar dragged to 298
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    // The top and bottom stay the theme's; the sides reach the window's edges, the right one against no gap at all.
    CHECK(tree.Shown(bar, "Margin").text == "-290,0,12,8");
    // What the backend needs to place the bar again by itself while the sidebar is dragged: the theme's margin.
    const std::vector<th::Placement> placements{th::Placement{bar, column, 8.0, 12.0, "-282,0,-4,8"}};
    CHECK(tree.placementWatched == placements);
    CHECK(th::WindowInsetMargin("-282,0,-4,8", 8.0, 12.0, th::NodeBox{200, 0, 1790, 1000}, 2000) == "-192,0,2,8");
    CHECK(th::WindowInsetMargin("-282,0,-4,8", std::nullopt, 12.0, th::NodeBox{200, 0, 1790, 1000}, 2000) ==
          "-282,0,2,8");  // one side only
    // A side inside the column is the theme's choice (a capsule centred under it): it stays.
    CHECK(th::WindowInsetMargin("0,0,8,8", 8.0, 12.0, th::NodeBox{200, 0, 1790, 1000}, 2000) == "0,0,8,8");
    CHECK(!th::WindowInsetMargin("", 8.0, 12.0, th::NodeBox{200, 0, 1790, 1000}, 2000));
    CHECK(log.str().find("WindowInset") == std::string::npos);  // not a property of the element: nothing refused

    // The sidebar narrower: the bar follows the column back, its left edge where it was in the window.
    tree.boxes[column] = th::NodeBox{200, 0, 1790, 1000};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(bar, "Margin").text == "-192,0,2,8");

    // Not laid out yet: the theme's own margin, and the column is still watched for the pass that follows.
    tree.boxes.clear();
    engine.Apply(theme, tree);
    CHECK(tree.Shown(bar, "Margin").text == "-282,0,-4,8");
    CHECK(tree.placementWatched == placements);

    engine.Restore(tree);
    CHECK(tree.Shown(bar, "Margin").text == "0,0,0,0");
    CHECK(tree.placementWatched.empty());  // or the next drag of the sidebar would write the theme's margin again
}

TEST_CASE(Engine_RestoreStopsWatchingTheWindowForTheTheme) {
    MemoryFiles files;
    files.files["user.css"] = "@media (min-width: 900px) { Button { opacity: 0.5; } }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    tree.Add(-1, "Button", "Play", {{"Opacity", {th::ValueKind::Number, "1"}}});
    tree.size = th::ViewSize{1000, 700};
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(tree.watched.size() == 1);
    tree.watchedOverPages = true;

    engine.Restore(tree);
    CHECK(tree.watched.empty());
    CHECK(!tree.watchedOverPages);
}

TEST_CASE(Engine_FitsASplitViewPaneInsteadOfLettingItFollowItsContent) {
    MemoryFiles files;
    files.files["user.css"] = "SplitView > Grid > Grid#PaneRoot { width: auto; horizontal-alignment: stretch; "
                              "margin: 64 14 98 0; }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    tree.Add(-1, "SplitView", "ContentSplitView", {{"OpenPaneLength", {th::ValueKind::Length, "360"}}});
    tree.Add(0, "Grid", "");
    th::NodeId pane = tree.Add(1, "Grid", "PaneRoot", {{"Width", {th::ValueKind::Length, "360"}},
                                                      {"HorizontalAlignment", {th::ValueKind::Keyword, "Left"}},
                                                      {"Margin", {th::ValueKind::Thickness, "0,0,0,0"}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    // A fixed width that fits the column, never one that follows the lyrics; the template keeps its alignment.
    CHECK(tree.Shown(pane, "Width").text == "346");
    CHECK(tree.Shown(pane, "HorizontalAlignment").text == "Left");
    CHECK(log.str().find("Refused: \"Grid#PaneRoot\" is placed by its SplitView's template: HorizontalAlignment") !=
          std::string::npos);

    int writesBefore = tree.writes;
    CHECK(engine.Apply(theme, tree).applied == 0);
    CHECK(tree.writes == writesBefore);

    engine.Restore(tree);
    CHECK(tree.Shown(pane, "Width").text == "360");
}

TEST_CASE(Theme_ListRowsDrawTheThemesSelection) {
    // Apple Music's lists never read the ListViewItem keys: the rows get them as their own selection colours.
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0A84FF\n";
    th::Theme veiled = Load(accent);
    CHECK(Assigned(veiled, ".list-item", "SelectedBackground") == "#330A84FF");
    CHECK(Assigned(veiled, ".list-item", "SelectedPointerOverBackground") == "#440A84FF");
    CHECK(Assigned(veiled, ".list-item", "SelectedPressedBackground") == "#550A84FF");

    // A theme that colours the rows itself keeps its colour.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0A84FF\n";
    own.files["user.css"] = ".list-item { selected-background: #FF112233; }\n";
    th::Theme kept = Load(own);
    CHECK(Assigned(kept, ".list-item", "SelectedBackground") == "#FF112233");
    CHECK(Assigned(kept, ".list-item", "SelectedPointerOverBackground") == "#440A84FF");

    // Without a colour, the rows keep Apple Music's.
    MemoryFiles none;
    none.files["user.css"] = ".lcd { opacity: 0.9; }\n";
    CHECK(Assigned(Load(none), ".list-item", "SelectedBackground") == "ABSENT");
}

TEST_CASE(Theme_ABackgroundOnASelectedRowGoesToItsSelectionBrushes) {
    // A row draws its selection over its background: Apple's grey covered `.list-item:selected { background }`.
    MemoryFiles files;
    files.files["user.css"] = ".list-item:selected { background: #33FF3B7A; }\nGrid:selected { background: #FF000000; }\n";
    th::Theme theme = Load(files);
    CHECK(Assigned(theme, ".list-item:selected", "SelectedBackground") == "#33FF3B7A");
    CHECK(Assigned(theme, ".list-item:selected", "SelectedPointerOverBackground") == "#33FF3B7A");
    CHECK(Assigned(theme, ".list-item:selected", "SelectedPressedBackground") == "#33FF3B7A");
    CHECK(Assigned(theme, ".list-item:selected", "Background") == "ABSENT");
    CHECK(Assigned(theme, "Grid:selected", "Background") == "#FF000000");  // not a list row: as written
}

TEST_CASE(Theme_ASongLitByTheThemeHasNoSecondLight) {
    // Apple's list row lit the whole width under the pointer, beside the theme's own light on the song.
    MemoryFiles lit;
    lit.files["user.css"] = ".track-row:hover { background: #22FFFFFF; }\n";
    th::Theme theme = Load(lit);
    CHECK(Assigned(theme, ".track-list-item", "PointerOverBackground") == "#00FFFFFF");
    CHECK(Assigned(theme, ".track-list-item", "PressedBackground") == "#00FFFFFF");

    // A theme that does not light the songs keeps Apple's light, and one that sets the row's light keeps its own.
    MemoryFiles unlit;
    unlit.files["user.css"] = ".track-row { corner-radius: 6; }\n";
    CHECK(Assigned(Load(unlit), ".track-list-item", "PointerOverBackground") == "ABSENT");
    MemoryFiles own;
    own.files["user.css"] = ".track-row:hover { background: #22FFFFFF; }\n"
                            ".track-list-item { hover-background: #11FFFFFF; }\n";
    CHECK(Assigned(Load(own), ".track-list-item", "PointerOverBackground") == "#11FFFFFF");
}

TEST_CASE(Theme_ATilesArtistLinkReadsLikeItsSubtitle) {
    // The artist under a tile is a link Apple colours in code: white on a light theme's page.
    MemoryFiles light;
    light.files["colors.ini"] = "[Base]\nTextFillColorSecondaryBrush = 5C5A55\n";
    CHECK(Assigned(Load(light), ".card-subtitle", "Foreground") == "#FF5C5A55");

    // A theme that colours the subtitles keeps its colour, and one without the key leaves Apple's.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nTextFillColorSecondaryBrush = 5C5A55\n";
    own.files["user.css"] = ".card-subtitle { color: #FF112233; }\n";
    CHECK(Assigned(Load(own), ".card-subtitle", "Foreground") == "#FF112233");
    MemoryFiles none;
    none.files["user.css"] = ".lcd { opacity: 0.9; }\n";
    CHECK(Assigned(Load(none), ".card-subtitle", "Foreground") == "ABSENT");
}

TEST_CASE(Theme_TheDisplaysLinesReadOnTheThemesBar) {
    // Apple colours the song's title and artist for the window's mode when it builds them: white on a light theme's
    // bar under a dark Windows. Both take the theme's text colours.
    MemoryFiles light;
    light.files["colors.ini"] = "[Base]\nTextFillColorPrimaryBrush = 1F1E1B\nTextFillColorSecondaryBrush = 5C5A52\n";
    th::Theme theme = Load(light);
    CHECK(Assigned(theme, ".track-title TextBlock", "Foreground") == "#FF1F1E1B");
    CHECK(Assigned(theme, ".track-artist TextBlock", "Foreground") == "#FF5C5A52");

    // A theme that colours a line keeps its colour, and one without colours leaves Apple's.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nTextFillColorPrimaryBrush = 1F1E1B\nTextFillColorSecondaryBrush = 5C5A52\n";
    own.files["user.css"] = ".track-artist TextBlock { color: #FF112233; }\n.track-title { color: #FF445566; }\n";
    th::Theme kept = Load(own);
    CHECK(Assigned(kept, ".track-artist TextBlock", "Foreground") == "#FF112233");
    CHECK(Assigned(kept, ".track-title TextBlock", "Foreground") == "ABSENT");
    MemoryFiles none;
    none.files["user.css"] = ".lcd { opacity: 0.9; }\n";
    CHECK(Assigned(Load(none), ".track-artist TextBlock", "Foreground") == "ABSENT");
}

TEST_CASE(Theme_ALitCardKeepsRoomAroundItsTitles) {
    // A tile lit under the pointer had its titles against the light's edge.
    MemoryFiles lit;
    lit.files["user.css"] = ".card:hover { background: #22FFFFFF; }\n";
    CHECK(Assigned(Load(lit), ".card", "Padding") == "8,8,8,8");

    // A tile that only grows or casts a shadow needs no room, and a theme's own padding stays.
    MemoryFiles shadow;
    shadow.files["user.css"] = ".card:hover { box-shadow: 22px; }\n";
    CHECK(Assigned(Load(shadow), ".card", "Padding") == "ABSENT");
    MemoryFiles own;
    own.files["user.css"] = ".card:hover { background: #22FFFFFF; }\n.card { padding: 6; }\n";
    CHECK(Assigned(Load(own), ".card", "Padding") == "6,6,6,6");
}

TEST_CASE(Theme_TheArtworkVeilTakesTheArtworksCorners) {
    // Apple's veil over the playing song's artwork is a square Rectangle: it showed a square over a rounded artwork.
    const char* veil = ".lcd-artwork-hover > Rectangle";
    MemoryFiles own;
    own.files["user.css"] = ".lcd-artwork-image { corner-radius: 12px; }\n";
    CHECK(Assigned(Load(own), veil, "CornerRadius") == "12,12,12,12");

    // The artwork's winning radius: .lcd-artwork-image outweighs .artwork, a snippet beats the theme.
    MemoryFiles both;
    both.files["user.css"] = ".lcd-artwork-image { corner-radius: 6px; }\n.artwork { corner-radius: 2px; }\n";
    CHECK(Assigned(Load(both), veil, "CornerRadius") == "6,6,6,6");
    MemoryFiles covers;
    covers.files["user.css"] = ".artwork { corner-radius: 9px; }\n";
    CHECK(Assigned(Load(covers), veil, "CornerRadius") == "9,9,9,9");

    // A theme that leaves the artwork alone leaves Apple's veil, and a theme's own veil stays.
    MemoryFiles none;
    none.files["user.css"] = ".lcd { opacity: 0.9; }\n";
    CHECK(Assigned(Load(none), veil, "CornerRadius") == "ABSENT");
    MemoryFiles placed;
    placed.files["user.css"] = ".lcd-artwork-image { corner-radius: 12px; }\n" + std::string(veil) +
                               " { corner-radius: 3px; }\n";
    CHECK(Assigned(Load(placed), veil, "CornerRadius") == "3,3,3,3");
}

TEST_CASE(Theme_ArtworkCornersLeaveArtistsRound) {
    // Apple lights an artist's round picture with a round shape: .artwork no longer reaches those pictures.
    std::vector<th::NodeInfo> nodes(4);
    nodes[0] = {1, "TileControl", "", "", -1, 0};
    nodes[1] = {2, "ArtworkImage", "", "ArtworkHasImage", 0, 1};
    nodes[2] = {3, "ArtworkImage", "", "CircleArtworkImage", 0, 1};
    nodes[3] = {4, "ArtworkImage", "", "", 0, 1};
    auto matches = [&](const char* name, int index) {
        std::optional<std::vector<std::string>> selectors = th::ClassSelectors(name);
        CHECK(selectors.has_value());
        if (!selectors) return false;
        return std::any_of(selectors->begin(), selectors->end(),
                           [&](const std::string& text) { return th::Matches(Sel(text.c_str()), nodes, index); });
    };
    CHECK(!matches("artwork", 1));
    CHECK(!matches("artwork", 2));
    CHECK(matches("artwork", 3));
    CHECK(matches("artist-artwork", 1));
    CHECK(matches("artist-artwork", 2));
    CHECK(!matches("artist-artwork", 3));
}

TEST_CASE(Theme_AlbumArtistTakesTheThemesLinkColour) {
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 3C7D5A\n";
    CHECK(Assigned(Load(accent), ".album-artist", "Foreground") == "#FF3C7D5A");

    // A Spicetify scheme's button colour is its accent, and a theme's own rule wins.
    MemoryFiles spicetify;
    spicetify.files["color.ini"] = "[Base]\nbutton = 3C7D5A\n";
    CHECK(Assigned(Load(spicetify), ".album-artist", "Foreground") == "#FF3C7D5A");
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 3C7D5A\n";
    own.files["user.css"] = ".album-artist { color: #FF112233; }\n";
    CHECK(Assigned(Load(own), ".album-artist", "Foreground") == "#FF112233");
}

TEST_CASE(Theme_ShuffleIconTakesTheAccentWhileOn) {
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    CHECK(Assigned(Load(accent), ".shuffle-button", "CheckedForeground") == "#FF4FD1FF");

    // A theme's own rule wins.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    own.files["user.css"] = ".shuffle-button { checked-color: #FF112233; }\n";
    CHECK(Assigned(Load(own), ".shuffle-button", "CheckedForeground") == "#FF112233");
}

TEST_CASE(Theme_RepeatIconTakesTheAccentWhileOn) {
    constexpr const char* kRepeatOn = ".repeat-button:checked .repeat-icon";
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    CHECK(Assigned(Load(accent), kRepeatOn, "Foreground") == "#FF4FD1FF");

    // A theme's own colour wins, and a theme with no accent leaves Apple's.
    MemoryFiles own = accent;
    own.files["user.css"] = ".repeat-icon { color: #FF112233; }\n";
    CHECK(Assigned(Load(own), kRepeatOn, "Foreground") == "ABSENT");
    MemoryFiles none;
    none.files["colors.ini"] = "[Base]\nTextFillColorPrimaryBrush = FFFFFF\n";
    CHECK(Assigned(Load(none), kRepeatOn, "Foreground") == "ABSENT");
}

TEST_CASE(Theme_PlaybarTogglesReadOnALightAccent) {
    // Lyrics and Up Next, while on, sit on the accent with Apple's white icon: on a light accent it vanished (Cinema).
    MemoryFiles light;
    light.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = E8E2D6\n";
    CHECK(Assigned(Load(light), ".lyrics-button", "CheckedForeground") == "#FF000000");
    CHECK(Assigned(Load(light), ".queue-button", "CheckedForeground") == "#FF000000");

    // A theme naming its text on the accent gets it; a dark accent with none keeps Apple's white.
    MemoryFiles named;
    named.files["colors.ini"] =
        "[Base]\nAccentFillColorDefaultBrush = CBA6F7\nTextOnAccentFillColorPrimaryBrush = 11111B\n";
    CHECK(Assigned(Load(named), ".lyrics-button", "CheckedForeground") == "#FF11111B");
    MemoryFiles dark;
    dark.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0F5C8A\n";
    CHECK(Assigned(Load(dark), ".lyrics-button", "CheckedForeground") == "ABSENT");

    // A theme's own rule wins.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = E8E2D6\n";
    own.files["user.css"] = ".lyrics-button { checked-color: #FF112233; }\n";
    CHECK(Assigned(Load(own), ".lyrics-button", "CheckedForeground") == "#FF112233");
}

TEST_CASE(Theme_UpNextClearAndAutoplayTakeTheAccent) {
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    CHECK(Assigned(Load(accent), ".queue-clear", "Foreground") == "#FF4FD1FF");
    CHECK(Assigned(Load(accent), ".queue-autoplay", "CheckedForeground") == "#FF4FD1FF");

    // So does the round of autoplay on the queue button, its sign dark on this light accent.
    CHECK(Assigned(Load(accent), ".autoplay-badge", "Background") == "#FF4FD1FF");
    CHECK(Assigned(Load(accent), ".autoplay-badge FontIcon", "Foreground") == "#FF000000");

    // A theme's own rules win; without an accent, Apple's red and blue stay.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    own.files["user.css"] = ".queue-clear { color: #FF112233; }\n.queue-autoplay { checked-color: #FF445566; }\n";
    CHECK(Assigned(Load(own), ".queue-clear", "Foreground") == "#FF112233");
    CHECK(Assigned(Load(own), ".queue-autoplay", "CheckedForeground") == "#FF445566");
    MemoryFiles none;
    none.files["user.css"] = ".queue { padding: 4; }\n";
    CHECK(Assigned(Load(none), ".queue-clear", "Foreground") == "ABSENT");
}

TEST_CASE(Theme_ProgressLineGlidesWithEveryTheme) {
    constexpr char kPlayed[] = ".scrubber Rectangle#HorizontalDecreaseRect";
    MemoryFiles plain;
    plain.files["user.css"] = ".queue { padding: 4; }\n";
    CHECK(Assigned(Load(plain), kPlayed, "Transition") == "width:1000");

    // A theme that sets its own transition there keeps it, `none` included.
    MemoryFiles own;
    own.files["user.css"] = std::string(kPlayed) + " { transition: none; }\n";
    CHECK(Assigned(Load(own), kPlayed, "Transition").empty());
}

TEST_CASE(Theme_SuggestionsMeetTheSearchBoxWithEveryTheme) {
    constexpr char kFrame[] = ".search-suggestions Border#SuggestionsContainer";
    MemoryFiles plain;
    plain.files["user.css"] = ".queue { padding: 4; }\n";
    CHECK(Assigned(Load(plain), kFrame, "Padding") == "0,0,0,2");
    CHECK(Assigned(Load(plain), kFrame, "BorderThickness") == "1,0,1,1");

    // A theme's own frame wins, side by side: its padding stays, the edge is still taken off.
    MemoryFiles own;
    own.files["user.css"] = std::string(kFrame) + " { padding: 6; }\n";
    CHECK(Assigned(Load(own), kFrame, "Padding") == "6,6,6,6");
    CHECK(Assigned(Load(own), kFrame, "BorderThickness") == "1,0,1,1");
}

TEST_CASE(Theme_ProgressLineTakesTheAccent) {
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    CHECK(Assigned(Load(accent), ".scrubber", "Foreground") == "#FF4FD1FF");

    // A theme's own colour wins, and without an accent the line keeps Apple Music's white.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    own.files["user.css"] = ".scrubber { color: #FFFFFFFF; }\n";
    CHECK(Assigned(Load(own), ".scrubber", "Foreground") == "#FFFFFFFF");
    MemoryFiles none;
    none.files["user.css"] = ".lcd { opacity: 0.9; }\n";
    CHECK(Assigned(Load(none), ".scrubber", "Foreground") == "ABSENT");
}

// Apple's bars keep the colour they had when the row was built: a new song's row kept the accent of the song before.
TEST_CASE(Theme_NowPlayingBarsTakeTheAccent) {
    MemoryFiles accent;
    accent.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    CHECK(Assigned(Load(accent), ".now-playing-indicator", "Foreground") == "#FF4FD1FF");

    // A theme's own colour wins, and without an accent the bars keep Apple Music's.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    own.files["user.css"] = ".now-playing-indicator { color: #FF112233; }\n";
    CHECK(Assigned(Load(own), ".now-playing-indicator", "Foreground") == "#FF112233");
    MemoryFiles none;
    none.files["user.css"] = ".lcd { opacity: 0.9; }\n";
    CHECK(Assigned(Load(none), ".now-playing-indicator", "Foreground") == "ABSENT");
}

TEST_CASE(Accent_ChosenOneReachesTheBarsAfterASongChange) {
    th::LoadOptions first;
    first.accent = th::Argb{0xFF, 0xE2, 0x76, 0x39};
    th::LoadOptions grey;
    grey.accent = th::Argb{0xFF, 0x80, 0x80, 0x80};
    CHECK(Assigned(th::LoadAccentOnly(first), ".now-playing-indicator", "Foreground") == "#FFE27639");
    CHECK(Assigned(th::LoadAccentOnly(grey), ".now-playing-indicator", "Foreground") == "#FF808080");
}

// Apple fades a tile's subtitle to 70% for its own grey: the theme's secondary text, faded too, fell under 4.5:1.
TEST_CASE(Theme_CardSubtitleTakesTheSecondaryTextAtFullOpacity) {
    MemoryFiles secondary;
    secondary.files["colors.ini"] = "[Base]\nTextFillColorSecondaryBrush = A3A19B\n";
    CHECK(Assigned(Load(secondary), ".card-subtitle", "Foreground") == "#FFA3A19B");
    CHECK(Assigned(Load(secondary), ".card-subtitle", "Opacity") == "1");

    // A theme that fades the subtitle itself keeps its opacity; without a secondary text, Apple's stays.
    MemoryFiles own;
    own.files["colors.ini"] = "[Base]\nTextFillColorSecondaryBrush = A3A19B\n";
    own.files["user.css"] = ".card-subtitle { opacity: 0.8; }\n";
    CHECK(Assigned(Load(own), ".card-subtitle", "Opacity") == "0.8");
    CHECK(Assigned(Load(own), ".card-subtitle", "Foreground") == "#FFA3A19B");
    MemoryFiles none;
    none.files["user.css"] = "Grid { margin: 1; }\n";
    CHECK(Assigned(Load(none), ".card-subtitle", "Opacity") == "ABSENT");
}

// Apple's shelf headers, tile captions and the search field's hint read Apple's own SecondaryTextBrush (white at
// 51%), which on a lighter page than Apple's (Nord's 3B4252) read at 3.99:1.
TEST_CASE(Theme_ApplesSecondaryTextFollowsADarkSchemesSecondaryText) {
    MemoryFiles files;
    files.files["colors.ini"] =
        "[Nord]\nApplicationPageBackgroundThemeBrush = 3B4252\nTextFillColorSecondaryBrush = D8DEE9\n\n"
        "[Latte]\nApplicationPageBackgroundThemeBrush = EFF1F5\nTextFillColorSecondaryBrush = 54576C\n\n"
        "[Own]\nApplicationPageBackgroundThemeBrush = 3B4252\nTextFillColorSecondaryBrush = D8DEE9\n"
        "SecondaryTextBrush = 112233\n\n"
        "[Bare]\nApplicationPageBackgroundThemeBrush = 3B4252\n";
    CHECK(ResourceValue(Load(files, {"Nord", nullptr, {}}), "SecondaryTextBrush") == "#FFD8DEE9");

    // Apple's dark captions over artwork read the same key: a light scheme's dark text would sink into the cover.
    CHECK(ResourceValue(Load(files, {"Latte", nullptr, {}}), "SecondaryTextBrush") == "ABSENT");
    CHECK(ResourceValue(Load(files, {"Own", nullptr, {}}), "SecondaryTextBrush") == "#FF112233");
    CHECK(ResourceValue(Load(files, {"Bare", nullptr, {}}), "SecondaryTextBrush") == "ABSENT");
}

TEST_CASE(Theme_SearchTopResultsTakeTheCardColour) {
    MemoryFiles card;
    card.files["colors.ini"] = "[Base]\nCardBackgroundFillColorDefaultBrush = 1C2742\n";
    CHECK(Assigned(Load(card), ".search-top-result", "Background") == "#FF1C2742");
    MemoryFiles none;
    none.files["user.css"] = "Grid { margin: 1; }\n";
    CHECK(Assigned(Load(none), ".search-top-result", "Background") == "ABSENT");
}

TEST_CASE(Theme_ProgressLineStopsBeforeARoundedDisplaysCorner) {
    MemoryFiles rounded;
    rounded.files["user.css"] = ".lcd { corner-radius: 14px; }\n";
    // Only as far in as the corner's curve at the line's height (2 above the edge), 14 - sqrt(14^2 - 12^2), halved and
    // rounded up: the line's template repeats its margin inside.
    CHECK(ScrubberMargin(Load(rounded)) == "0,0,4,0");
    MemoryFiles slight;
    slight.files["user.css"] = ".lcd { corner-radius: 2px; }\n";
    CHECK(ScrubberMargin(Load(slight)) == "ABSENT");

    // A theme that places the line itself keeps its own margin, and a square display needs none.
    MemoryFiles placed;
    placed.files["user.css"] = ".lcd { corner-radius: 14px; }\n.scrubber { margin: 0 4 0 0; }\n";
    CHECK(ScrubberMargin(Load(placed)) == "0,0,4,0");
    MemoryFiles square;
    square.files["user.css"] = ".lcd { background: #FF000000; }\n";
    CHECK(ScrubberMargin(Load(square)) == "ABSENT");
}

TEST_CASE(Theme_AnImageOnTheProgressLineGetsRoomToShow) {
    // The line is 6 high and clips what it holds: given 18 it clips nothing, moved 12 down it stays where it was.
    const char* mascot = ".scrubber Grid#HorizontalTemplate::after { content: url(\"cat.gif\"); grid-column: 1; }\n";
    MemoryFiles theme;
    theme.files["cat.gif"] = "GIF89a";
    theme.files["user.css"] = mascot;
    th::Theme loaded = Load(theme);
    CHECK(Assigned(loaded, ".scrubber", "Height") == "18");
    CHECK(Assigned(loaded, ".scrubber", "RenderTransform") == "1,1,0,0,12");

    MemoryFiles snippetFiles;
    snippetFiles.files["cat.gif"] = "GIF89a";
    snippetFiles.files["user.css"] = mascot;
    th::Theme snippet = th::LoadSnippet("mascot", "C:/snippets/mascot", snippetFiles, nullptr);
    CHECK(Assigned(snippet, ".scrubber", "Height") == "18");

    // A theme that sizes the line itself keeps its own height, and a line without an image keeps Apple's.
    MemoryFiles sized;
    sized.files["cat.gif"] = "GIF89a";
    sized.files["user.css"] = std::string(mascot) + ".scrubber { height: 24; }\n";
    CHECK(Assigned(Load(sized), ".scrubber", "Height") == "24");
    CHECK(Assigned(Load(sized), ".scrubber", "RenderTransform") == "ABSENT");
    MemoryFiles plain;
    plain.files["user.css"] = ".scrubber { color: #FFFFFFFF; }\n";
    CHECK(Assigned(Load(plain), ".scrubber", "Height") == "ABSENT");
}

TEST_CASE(Spicetify_ThemeRulesWinOverTheTranslatedOnes) {
    auto sidebar = [](const th::Theme& theme) {
        FakeTree tree;  // the window's sidebar, which the translation's .sidebar finds
        tree.Add(-1, "NavigationView", "NavView");
        tree.Add(0, "Grid", "RootGrid");
        tree.Add(1, "Grid", "");
        tree.Add(2, "SplitView", "RootSplitView");
        tree.Add(3, "Grid", "");
        th::NodeId pane = tree.Add(4, "Grid", "PaneRoot", {{"Background", Brush("#FF000000")}});
        std::ostringstream log;
        ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
        th::ThemeEngine engine(journal);
        engine.Apply(theme, tree);
        return tree.Shown(pane, "Background").text;
    };
    MemoryFiles files;
    files.files["color.ini"] = "[Base]\nsidebar = 112233\n";
    CHECK(sidebar(Load(files)) == "#FF112233");  // the translation alone
    files.files["user.css"] = "Grid { background: #FF445566; }\n";  // less precise than .sidebar, but the theme's
    CHECK(sidebar(Load(files)) == "#FF445566");
}

TEST_CASE(Theme_ArtworkIsTheSongPlayingAsABackground) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#PageRoot { background: artwork; }\nGrid#A { background: artwork contain; }\n"
                              "Grid#B { background: artwork sideways; }\n";
    th::Theme theme = Load(files);
    const th::Assignment* cover = AssignmentFor(theme, "Grid#PageRoot", "Background");
    CHECK(cover && cover->value.kind == th::ValueKind::Image && cover->value.text == "artwork:|UniformToFill");
    const th::Assignment* contain = AssignmentFor(theme, "Grid#A", "Background");
    CHECK(contain && contain->value.text == "artwork:|Uniform");
    CHECK(AssignmentFor(theme, "Grid#B", "Background") == nullptr);
    CHECK(!ProblemContaining(theme, "unknown image fit").empty());
}

TEST_CASE(Spicetify_ReadsTheKeysOfSpicetifyOne) {
    MemoryFiles files;
    files.files["color.ini"] = "[Base]\nmain_fg = FFFFFF\nmain_bg = 000000\nsidebar_and_player_bg = 101010\n";
    th::Theme theme = Load(files);
    CHECK(ResourceValue(theme, "TextFillColorPrimaryBrush") == "#FFFFFFFF");
    CHECK(AssignmentFor(theme, "BackDrop", "Background") != nullptr);  // player falls back to the sidebar colour
    CHECK(theme.variables.count("spice-text") == 1);
    CHECK(theme.dark.has_value() && *theme.dark);
}

TEST_CASE(Theme_NeedsAtLeastOneThemeFile) {
    MemoryFiles files;
    files.files["readme.txt"] = "not a theme";
    th::Theme theme = Load(files);
    CHECK(!theme.usable);
    CHECK(!ProblemContaining(theme, "not a theme").empty());
}

TEST_CASE(Theme_ReportsBadRulesWithTheirLineAndKeepsTheGoodOnes) {
    MemoryFiles files;
    files.files["user.css"] = "TextBlock {\n  font-size: wide;\n  unknown-prop: 3;\n  background: #FFF;\n}\n";

    th::Theme theme = Load(files);
    CHECK(theme.usable);
    CHECK(OwnRules(theme) == 1);
    CHECK(!ProblemContaining(theme, "line 2").empty());
    CHECK(!ProblemContaining(theme, "line 3").empty());
    if (OwnRules(theme) == 1) CHECK(theme.assignments[0].line == 4);
}

namespace {

// Builds the same small page for each engine test:
//   Page                       background #FF000000
//     Grid#Bar                 background #FF0000FF
//       TextBlock     (e2)     foreground, font size, visibility
//     TextBlock#Title (e3)     foreground, font size, visibility
//     Border#Hide     (e4)     visibility, background
FakeTree MakePage() {
    FakeTree tree;
    tree.Add(-1, "Page", "", {{"Background", Brush("#FF000000")}});
    tree.Add(0, "Grid", "Bar", {{"Background", Brush("#FF0000FF")}});
    tree.Add(1, "TextBlock", "", {{"Foreground", Brush("#FF111111")},
                                  {"FontSize", {th::ValueKind::Length, "12"}},
                                  {"Visibility", {th::ValueKind::Visibility, "Visible"}}});
    tree.Add(0, "TextBlock", "Title", {{"Foreground", Brush("#FF111111")},
                                       {"FontSize", {th::ValueKind::Length, "12"}},
                                       {"Visibility", {th::ValueKind::Visibility, "Visible"}}});
    tree.Add(0, "Border", "Hide", {{"Visibility", {th::ValueKind::Visibility, "Visible"}},
                                   {"Background", Brush("#FF000000")}});
    return tree;
}

constexpr const char* kPageRules =
    "Page { background: #FF101010; }\n"
    "Grid#Bar { background: #FF202020; }\n"
    "TextBlock { color: #FFEEEEEE; }\n"
    "Grid TextBlock { font-size: 20px; }\n"
    "TextBlock#Title { color: #FF00FF00; }\n"
    "TextBlock { visibility: collapsed !important; }\n"
    "#Hide { visibility: collapsed; }\n";

}  // namespace

TEST_CASE(Engine_RestoreClearsWhatTheElementOnlyInherited) {
    MemoryFiles files;
    files.files["user.css"] = "FontIcon { color: #FF000000; }\nTextBlock { color: #FF00FF00; }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    th::NodeId icon = tree.Add(-1, "FontIcon", "", {{"Foreground", Brush("#FFE4E4E4")}});
    th::NodeId text = tree.Add(-1, "TextBlock", "", {{"Foreground", Brush("#FF111111")}});
    tree.notOwn.insert({icon, "Foreground"});  // the icon shows its button's colour
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(tree.Shown(icon, "Foreground").text == "#FF000000");
    engine.Restore(tree);

    // The icon gets no fixed colour back, so it follows its button again; the text had its own and gets it back.
    CHECK(tree.Shown(icon, "Foreground") == th::kNoOwnValue);
    CHECK(tree.Shown(text, "Foreground").text == "#FF111111");
}

TEST_CASE(Engine_TellsTheTreeEachOriginalItGivesBackOnRestore) {
    MemoryFiles files;
    files.files["user.css"] = "TextBlock { text-align: center; visibility: visible; }\n";
    FakeTree tree;
    th::NodeId line = tree.Add(-1, "TextBlock", "", {{"TextAlignment", {th::ValueKind::Keyword, "Left"}},
                                                     {"Visibility", {th::ValueKind::Visibility, "Collapsed"}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(Load(files), tree);
    CHECK(tree.givenBack.empty());

    engine.Restore(tree);

    const auto given = [&](const char* property) {
        return std::count(tree.givenBack.begin(), tree.givenBack.end(), std::make_pair(line, std::string(property)));
    };
    CHECK(tree.givenBack.size() == 2);
    CHECK(given("TextAlignment") == 1);
    CHECK(given("Visibility") == 1);
}

TEST_CASE(Engine_TellsTheTreeAnOriginalGivenBackWhenItsMediaStopsMatching) {
    MemoryFiles files;
    files.files["user.css"] = "@media (max-width: 1000px) { TextBlock { visibility: visible; } }\n";
    FakeTree tree;
    tree.size = th::ViewSize{800, 600};
    th::NodeId time = tree.Add(-1, "TextBlock", "Time", {{"Visibility", {th::ValueKind::Visibility, "Collapsed"}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    th::Theme theme = Load(files);
    engine.Apply(theme, tree);
    CHECK(tree.elements[0].properties["Visibility"].text == "Visible");
    CHECK(tree.givenBack.empty());

    tree.size = th::ViewSize{1200, 600};
    engine.Apply(theme, tree);

    CHECK(tree.givenBack.size() == 1);
    CHECK(!tree.givenBack.empty() && tree.givenBack[0] == std::make_pair(time, std::string("Visibility")));
}

TEST_CASE(Engine_AppliesTheCascadeAndRestoresTheOriginals) {
    MemoryFiles files;
    files.files["user.css"] = kPageRules;
    th::Theme theme = Load(files);

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK(first.applied == 8);
    CHECK(first.refused == 0);
    CHECK(engine.Active());
    CHECK(engine.OriginalCount() == 8);

    CHECK(tree.elements[0].properties["Background"].text == "#FF101010");  // the page rule
    CHECK(tree.elements[1].properties["Background"].text == "#FF202020");
    CHECK(tree.elements[2].properties["Foreground"].text == "#FFEEEEEE");  // TextBlock beats nothing here
    CHECK(tree.elements[2].properties["FontSize"].text == "20");           // Grid TextBlock, under Grid#Bar
    CHECK(tree.elements[3].properties["Foreground"].text == "#FF00FF00");  // #Title beats TextBlock on names
    CHECK(tree.elements[3].properties["FontSize"].text == "12");           // not under the grid
    CHECK(tree.elements[2].properties["Visibility"].text == "Collapsed");  // !important
    CHECK(tree.elements[4].properties["Visibility"].text == "Collapsed");  // #Hide
    CHECK(tree.elements[4].properties["Background"].text == "#FF000000");  // no rule for it

    // Applying again writes nothing: the values are already in place.
    int writesBefore = tree.writes;
    th::ThemeEngine::Report second = engine.Apply(theme, tree);
    CHECK(second.applied == 0);
    CHECK(second.unchanged == 8);
    CHECK(tree.writes == writesBefore);

    engine.Restore(tree);
    CHECK(!engine.Active());
    CHECK(engine.OriginalCount() == 0);
    CHECK(tree.elements[0].properties["Background"].text == "#FF000000");
    CHECK(tree.elements[1].properties["Background"].text == "#FF0000FF");
    CHECK(tree.elements[2].properties["Foreground"].text == "#FF111111");
    CHECK(tree.elements[2].properties["FontSize"].text == "12");
    CHECK(tree.elements[2].properties["Visibility"].text == "Visible");
    CHECK(tree.elements[3].properties["Foreground"].text == "#FF111111");
    CHECK(tree.elements[4].properties["Visibility"].text == "Visible");

    CHECK(log.str().find("Applied: Page Background = #FF101010") != std::string::npos);
    CHECK(log.str().find("Theme removed: 8 value(s) restored") != std::string::npos);
}

TEST_CASE(Engine_RefusesWhatAnElementCannotTake) {
    MemoryFiles files;
    files.files["user.css"] = "Border { font-family: Arial; }\n";
    th::Theme theme = Load(files);

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(report.applied == 0);
    CHECK(report.refused == 1);  // the Border has no FontFamily; the refusal is written once
    CHECK(log.str().find("Refused: \"Border#Hide\" has no property FontFamily") != std::string::npos);

    engine.Apply(theme, tree);
    CHECK(log.str().find("Refused") == log.str().rfind("Refused"));
}

TEST_CASE(Engine_LeavesTheFontOfAnIconAlone) {
    MemoryFiles files;
    files.files["user.css"] = "TextBlock { font-family: Arial; font-size: 20px; }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    std::map<std::string, th::Value> font = {{"FontFamily", {th::ValueKind::Text, "Segoe UI"}},
                                             {"FontSize", {th::ValueKind::Length, "12"}}};
    tree.Add(-1, "Grid", "Bar");
    th::NodeId text = tree.Add(0, "TextBlock", "", font);
    th::NodeId icon = tree.Add(0, "TextBlock", "Star", font);
    tree.elements[2].info.icon = true;  // TextBlock#Star draws an icon glyph
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(tree.Shown(text, "FontFamily").text == "Arial");
    CHECK(tree.Shown(icon, "FontFamily").text == "Segoe UI");
    CHECK(tree.Shown(icon, "FontSize").text == "20");  // the rest of the rule still applies to it
    CHECK(log.str().find("Refused") == std::string::npos);
}

// A shelf's title is a Grid (.shelf-title), which has no font: its font goes to the texts inside it, as in CSS, while
// its background stays on the Grid. A text's own rule, and a control with its own rule, keep theirs.
TEST_CASE(Engine_PassesAPanelsFontToTheTextsInside) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#Header { font-family: Georgia; font-weight: 700; background: #FF112233; }\n"
                              "TextBlock#Own { font-weight: 300; }\n"
                              "ContentControl#Box { font-weight: 500; }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    std::map<std::string, th::Value> font = {{"FontFamily", {th::ValueKind::Text, "SF Hello"}},
                                             {"FontWeight", {th::ValueKind::Number, "600"}}};
    th::NodeId header = tree.Add(-1, "Grid", "Header", {{"Background", Brush("#FF000000")}});
    th::NodeId stack = tree.Add(0, "StackPanel", "");
    tree.elements[header - 1].info.panel = true;
    tree.elements[stack - 1].info.panel = true;
    th::NodeId title = tree.Add(1, "TextBlock", "Title", font);
    th::NodeId own = tree.Add(1, "TextBlock", "Own", font);
    tree.Add(0, "ContentControl", "Box", font);
    th::NodeId boxed = tree.Add(4, "TextBlock", "Boxed", font);
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(report.refused == 0);
    CHECK(log.str().find("has no property") == std::string::npos);
    CHECK(tree.Shown(header, "Background").text == "#FF112233");
    CHECK(tree.Shown(title, "FontFamily").text == "Georgia");
    CHECK(tree.Shown(title, "FontWeight").text == "700");
    CHECK(tree.Shown(own, "FontWeight").text == "300");    // its own rule wins
    CHECK(tree.Shown(own, "FontFamily").text == "Georgia");
    CHECK(tree.Shown(boxed, "FontWeight").text == "600");  // under a control that takes the weight itself
    CHECK(tree.Shown(boxed, "FontFamily").text == "Georgia");
    CHECK(engine.Apply(theme, tree).applied == 0);  // settled

    engine.Restore(tree);
    CHECK(tree.Shown(title, "FontFamily").text == "SF Hello");
    CHECK(tree.Shown(title, "FontWeight").text == "600");
    CHECK(tree.Shown(header, "Background").text == "#FF000000");
}

// The rows scrolling builds get what a whole pass gives them, from the panels above them too, and nothing else moves.
TEST_CASE(Engine_GoesOverNewRowsAlone) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#Page { color: #FF445566; }\n"
                              "Grid#Page:has(ListView) Button { background: #FF112233; }\n"
                              "ListViewItem:first-child { background: #FF778899; }\n";
    th::Theme theme = Load(files);
    FakeTree tree;
    const std::map<std::string, th::Value> plain = {{"Background", Brush("#FF000000")}};
    tree.Add(-1, "Grid", "Page");
    tree.elements[0].info.panel = true;
    tree.Add(0, "ListView", "");
    th::NodeId first = tree.Add(1, "ListViewItem", "", plain);
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    CHECK(!engine.ApplyRows(theme, tree, {tree.Snapshot(), {0, 0, 1}}));  // the theme is not on yet
    engine.Apply(theme, tree);
    CHECK(tree.Shown(first, "Background").text == "#FF778899");

    th::NodeId second = tree.Add(1, "ListViewItem", "", plain);
    th::NodeId button = tree.Add(3, "Button", "", plain);
    th::NodeId text = tree.Add(4, "TextBlock", "", {{"Foreground", Brush("#FFFFFFFF")}});
    tree.elements[first - 1].properties["Background"] = Brush("#FF000000");  // Apple's again: the whole pass that follows sees it
    std::optional<th::ThemeEngine::Report> report = engine.ApplyRows(theme, tree, {tree.Snapshot(), {0, 0, 0, 1, 1, 1}});
    REQUIRE(report.has_value());
    CHECK(report->applied == 2);
    CHECK(tree.Shown(button, "Background").text == "#FF112233");
    CHECK(tree.Shown(text, "Foreground").text == "#FF445566");
    CHECK(tree.Shown(second, "Background").text == "#FF000000");
    CHECK(tree.Shown(first, "Background").text == "#FF000000");
    CHECK(engine.Apply(theme, tree).applied == 1);

    engine.Restore(tree);
    CHECK(tree.Shown(button, "Background").text == "#FF000000");
    CHECK(tree.Shown(text, "Foreground").text == "#FFFFFFFF");
}

TEST_CASE(Engine_AsksForAWholePassWhenARuleMovesANewRow) {
    MemoryFiles files;
    files.files["user.css"] = "NavigationViewItem#Radio { order: 1; }\n";
    th::Theme theme = Load(files);
    FakeTree tree;
    tree.Add(-1, "StackPanel", "Items");
    tree.Add(0, "NavigationViewItem", "Home", {{"Order", {th::ValueKind::Number, "0"}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);
    tree.Add(0, "NavigationViewItem", "Radio", {{"Order", {th::ValueKind::Number, "1"}}});
    CHECK(!engine.ApplyRows(theme, tree, {tree.Snapshot(), {0, 0, 1}}));
    CHECK(engine.ApplyRows(theme, tree, {tree.Snapshot(), {0, 1, 0}}).has_value());
}

// An id is an address, which a new element can take from one that is gone. It was given back the values of that one: a
// row built while scrolling took the colour Apple Music had for another element.
TEST_CASE(Engine_ForgetsAnElementWhoseIdWentToAnotherOne) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#Card { background: #FF112233; }\n";
    th::Theme theme = Load(files);
    for (const bool rows : {false, true}) {
        FakeTree tree;
        th::NodeId id = tree.Add(-1, "Grid", "Card", {{"Background", Brush("#FFAA0000")}});
        std::ostringstream log;
        ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
        th::ThemeEngine engine(journal);
        engine.Apply(theme, tree);
        CHECK(tree.Shown(id, "Background").text == "#FF112233");

        tree.elements[id - 1].info.name = "Other";
        tree.elements[id - 1].info.reborn = true;
        tree.elements[id - 1].properties["Background"] = Brush("#FF00BB00");
        if (rows) {
            CHECK(engine.ApplyRows(theme, tree, {tree.Snapshot(), {1}}).has_value());
        } else {
            engine.Apply(theme, tree);
        }
        CHECK(tree.Shown(id, "Background").text == "#FF00BB00");
        engine.Restore(tree);
        CHECK(tree.Shown(id, "Background").text == "#FF00BB00");
    }
}

// What the engine refuses on: a Grid has no TextWrapping, and Apple Music holds no value for the colour key.
TEST_CASE(Engine_KeepsRefusedElementsOnlyWhenAskedTo) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#Header { white-space: nowrap; background: $AccentFillColorDefaultBrush; }\n";
    th::Theme theme = Load(files);

    for (bool record : {false, true}) {
        FakeTree tree;
        th::NodeId header = tree.Add(-1, "Grid", "Header", {{"Background", Brush("#FF000000")}});
        std::ostringstream log;
        ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
        th::ThemeEngine engine(journal);
        engine.RecordRefusedElements(record);

        CHECK(engine.Apply(theme, tree).refused == 2);
        CHECK(engine.Refusals().size() == 2);
        for (const auto& [key, refusal] : engine.Refusals()) {
            CHECK(!refusal.message.empty());
            // The colour refusal names its element as the other one does (not left with none)
            CHECK(refusal.elements == (record ? std::set<th::NodeId>{header} : std::set<th::NodeId>{}));
        }
    }
}

// light-dark() follows the mode of the element, not the theme's scheme: Apple draws an album's page dark or light for its
// colour, and the artist's name was the same red on both.
TEST_CASE(Properties_LightDarkFollowsTheElementsMode) {
    MemoryFiles files;
    files.files["user.css"] = "#Artist { color: light-dark(#D8000000, #FFFFFF); }\n";
    th::Theme theme = Load(files);
    FakeTree tree;
    th::NodeId artist = tree.Add(-1, "TextBlock", "Artist", {{"Foreground", Brush("#FFFA2D48")}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);
    CHECK(tree.Read(artist, "Foreground")->text == "#D8000000");
    tree.dark.insert(artist);
    engine.Apply(theme, tree);
    CHECK(tree.Read(artist, "Foreground")->text == "#FFFFFFFF");
    engine.Restore(tree);
    CHECK(tree.Read(artist, "Foreground")->text == "#FFFA2D48");

    for (const char* wrong : {"light-dark(#000)", "light-dark(#000, #FFF, #000)", "light-dark(#000, blurple)",
                              "light-dark(#000, $TextFillColorPrimaryBrush)"}) {
        files.files["user.css"] = std::string("#Artist { color: ") + wrong + "; }\n";
        CHECK(AssignmentFor(Load(files), "#Artist", "Foreground") == nullptr);
    }
}

TEST_CASE(Properties_OwnColour) {
    auto value = [](const std::string& text) {
        MemoryFiles files;
        files.files["user.css"] = "#Tint { background: " + text + "; }\n";
        th::Theme theme = Load(files);
        const th::Assignment* tint = AssignmentFor(theme, "#Tint", "Background");
        return tint ? tint->value.text : "refused";
    };
    CHECK(value("own(0.4)") == "own(0.4)");
    CHECK(value("OWN( .25 , Dark )") == "own(0.25, dark)");
    for (const char* wrong : {"own()", "own(2)", "own(0.4, light)", "own(0.4, dark, 1)", "own(0.4, #80112233)"}) {
        CHECK(value(wrong) == "refused");
    }
    CHECK(value("own(0.4, dark, #123)") == "own(0.4, dark, #FF112233)");
    CHECK(value("linear-gradient(to bottom, own( 0.4 , dark, #1E1E1E ), #1E1E1E 45%)") ==
          "0.5,0,0.5,1;own(0.4, dark, #FF1E1E1E)@0;#FF1E1E1E@0.45");
    for (const char* wrong : {"linear-gradient(own(0.4), #1E1E1E)", "linear-gradient(#1E1E1E, own(0.4, #1E1E1E))",
                              "linear-gradient(own(0.4, #1E1E1E), #801E1E1E)", "linear-gradient(own(0.4, #1E1E1E), #1E1E1E, #000)"}) {
        CHECK(value(wrong) == "refused");
    }

    using Own = th::OwnColour;
    CHECK(th::ReadOwnColour({th::ValueKind::Color, "own(0.25, dark)"}) == (Own{0.25, true, std::nullopt}));
    CHECK(th::ReadOwnColour({th::ValueKind::Color, "own(1)"}) == (Own{1, false, std::nullopt}));
    CHECK(!th::ReadOwnColour({th::ValueKind::Color, "#FF000000"}));
    CHECK(!th::ReadOwnColour({th::ValueKind::Text, "own(1)"}));
    std::optional<th::OwnGradient> gradient =
        th::ReadOwnGradient({th::ValueKind::Gradient, "0.5,0,0.5,1;own(0.4, dark, #FF1E1E1E)@0.1;#FF102030@0.45"});
    CHECK(gradient && gradient->from == (Own{0.4, true, th::Argb{0xFF, 0x1E, 0x1E, 0x1E}}) && gradient->fromOffset == 0.1);
    CHECK(gradient && gradient->to == (th::Argb{0xFF, 0x10, 0x20, 0x30}) && gradient->toOffset == 0.45 && gradient->line.y2 == 1);
    CHECK(!th::ReadOwnGradient({th::ValueKind::Gradient, "0.5,0,0.5,1;#FF000000@0;#FF102030@0.45"}));

    // The opacity multiplies Apple's; `dark` darkens a light colour until white reads on it and leaves a dark one alone.
    CHECK(th::ShowOwnColour({0x80, 0x40, 0x20, 0x10}, {0.5, false, std::nullopt}) == (th::Argb{0x40, 0x40, 0x20, 0x10}));
    CHECK(th::ShowOwnColour({0xFF, 0x00, 0x26, 0x3F}, {0.4, true, std::nullopt}) == (th::Argb{0x66, 0x00, 0x26, 0x3F}));
    // Over a colour, opaque; no colour of Apple's leaves that one.
    CHECK(th::ShowOwnColour({0xFF, 0xFF, 0x00, 0x00}, {0.5, false, th::Argb{0xFF, 0, 0, 0}}) == (th::Argb{0xFF, 0x80, 0, 0}));
    CHECK(th::ShowOwnColour({0, 0, 0, 0}, {0.5, false, th::Argb{0xFF, 9, 9, 9}}) == (th::Argb{0xFF, 9, 9, 9}));
    const th::Argb darkened = th::ShowOwnColour({0xFF, 0xFF, 0xFF, 0xFF}, {1, true, std::nullopt});
    CHECK(th::ContrastRatio({0xFF, 0xFF, 0xFF, 0xFF}, darkened) >= 7);
}

// `own()` starts from Apple Music's colour: a value of the theme before it is taken off first.
TEST_CASE(Engine_OwnColourStartsFromTheOriginal) {
    MemoryFiles plain, own;
    plain.files["user.css"] = "#Tint { background: #FF0000; }\n";
    own.files["user.css"] = "#Tint { background: own(0.4); }\n";
    th::Theme red = Load(plain), tinted = Load(own);
    FakeTree tree;
    th::NodeId tint = tree.Add(-1, "Border", "Tint", {{"Background", Brush("#FF00263F")}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(red, tree);
    const int before = tree.writes;
    engine.Apply(tinted, tree);
    CHECK(tree.writes == before + 2);  // the original, then the theme's
    CHECK(tree.Shown(tint, "Background").text == "own(0.4)");
    CHECK(engine.Apply(tinted, tree).applied == 0);
    engine.Restore(tree);
    CHECK(tree.Shown(tint, "Background").text == "#FF00263F");
}

// An element that cannot take `own()` (a control) keeps Apple Music's value, also one set later.
TEST_CASE(Engine_RefusedOwnColourLeavesAppleAlone) {
    MemoryFiles files;
    files.files["user.css"] = "#Tint { background: own(0.4); }\n#Name { color: own(0.4); }\n"
                              "#Name { border-color: linear-gradient(own(0.4, #1E1E1E), #1E1E1E); }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.size() == 2);  // the color and the border
    FakeTree tree;
    tree.refusedProperties.insert("Background");
    th::NodeId tint = tree.Add(-1, "Button", "Tint", {{"Background", Brush("#FF00263F")}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);
    CHECK(engine.Originals().empty());
    tree.elements[0].properties["Background"] = Brush("#FF182469");
    engine.Apply(theme, tree);
    engine.Restore(tree);
    CHECK(tree.Shown(tint, "Background").text == "#FF182469");
}

TEST_CASE(Engine_ScalesEachTextFromItsOwnSize) {
    MemoryFiles files;
    files.files["user.css"] = "TextBlock { font-size: 120%; }\nTextBlock:hover { font-size: 1.5em; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree;
    tree.singlePrecision = true;
    th::NodeId body = tree.Add(-1, "TextBlock", "Body", {{"FontSize", {th::ValueKind::Length, "14"}}});
    th::NodeId title = tree.Add(-1, "TextBlock", "Title", {{"FontSize", {th::ValueKind::Length, "28"}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    auto size = [&](th::NodeId id, const char* pixels) {
        return th::SameValue(tree.Shown(id, "FontSize"), {th::ValueKind::Length, pixels});
    };

    engine.Apply(theme, tree);
    CHECK(size(body, "16.8"));
    CHECK(size(title, "33.6"));  // still twice the body text

    // The next pass reads back 16.799999237060547, the same size, and still starts from the size before the theme.
    CHECK(engine.Apply(theme, tree).applied == 0);
    CHECK(size(body, "16.8"));

    tree.PointerEnter(title);
    CHECK(size(title, "50.4"));  // 150% of the theme's size underneath
    tree.PointerExit(title);

    engine.Restore(tree);
    CHECK(tree.Shown(body, "FontSize").text == "14");
    CHECK(tree.Shown(title, "FontSize").text == "28");
}

TEST_CASE(Theme_AFontRoleTakesPixels) {
    MemoryFiles files;
    files.files["user.css"] = ":root { --font-body-size: 120%; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.size() == 1);
    if (!theme.problems.empty()) CHECK(theme.problems[0].find("a font role takes pixels") != std::string::npos);

    files.files["user.css"] = ":root { --font-title-size: auto; }\n";
    theme = Load(files);
    CHECK(theme.problems.size() == 1);
    CHECK(ampify::Json::Parse(th::FontRolesJson(&theme)).has_value());
}

TEST_CASE(Engine_ForgetsOriginalsOfElementsThatWentAway) {
    MemoryFiles files;
    files.files["user.css"] = kPageRules;
    th::Theme theme = Load(files);

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(engine.OriginalCount() == 8);

    tree.Remove(3);  // the TextBlock under Grid#Bar is closed: its three originals cannot be restored any more
    engine.Apply(theme, tree);
    CHECK(engine.OriginalCount() == 5);
}

TEST_CASE(Engine_AppliesColoursResourcesAndDictionaries) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0A84FF\nGhost = 111111\n";
    files.files["resources.xaml"] = "<ResourceDictionary><SolidColorBrush x:Key=\"AccentFillColorDefaultBrush\"/>"
                                    "</ResourceDictionary>";
    std::set<std::string> allowed{"AccentFillColorDefaultBrush"};
    th::Theme theme = Load(files, {"", &allowed, {}});
    CHECK(theme.usable);

    FakeTree tree;
    tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF000000");
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(tree.resources["AccentFillColorDefaultBrush"].text == "#FF0A84FF");
    CHECK(report.refused == 1);  // Ghost is not an application resource
    CHECK(log.str().find("resource missing from the app: Ghost") != std::string::npos);
    CHECK(tree.dictionary == theme.resourceDictionary);

    engine.Restore(tree);
    CHECK(tree.resources["AccentFillColorDefaultBrush"].text == "#FF000000");
    CHECK(tree.dictionary.empty());
}

TEST_CASE(Engine_ARefusedResourceIsNotTriedAgainUntilItsValueChanges) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Base]\nToggleButtonBorderBrushChecked = 0A84FF\n";
    th::Theme theme = Load(files);
    FakeTree tree;
    tree.resources["ToggleButtonBorderBrushChecked"] = Brush("#FF000000");
    tree.refusedResources.insert("ToggleButtonBorderBrushChecked");
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    CHECK(engine.Apply(theme, tree).refused == 1);
    const int readsAfterFirst = tree.resourceReads["ToggleButtonBorderBrushChecked"];
    th::ThemeEngine::Report again = engine.Apply(theme, tree);

    CHECK(again.refused == 1);
    CHECK(tree.resourceReads["ToggleButtonBorderBrushChecked"] == readsAfterFirst);  // not read again
    files.files["colors.ini"] = "[Base]\nToggleButtonBorderBrushChecked = 30D158\n";
    engine.Apply(Load(files), tree);
    CHECK(tree.resourceReads["ToggleButtonBorderBrushChecked"] > readsAfterFirst);  // a new value is tried
}

TEST_CASE(Engine_DoesNotRefuseAValueForAnElementGoneSinceTheSnapshot) {
    // The hidden chevron of an AppBarButton is listed, then cannot be reached: nothing to write, and no fault of the
    // theme either.
    MemoryFiles files;
    files.files["user.css"] = "Button FontIcon { foreground: #FF000000; }\n";
    th::Theme theme = Load(files);
    FakeTree tree;
    tree.Add(-1, "Button", "Play");
    th::NodeId icon = tree.Add(0, "FontIcon", "", {{"Foreground", Brush("#FFFFFFFF")}});
    th::NodeId chevron = tree.Add(0, "FontIcon", "SubItemChevron");
    tree.unreachable.insert(chevron);
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(report.refused == 0);
    CHECK(report.applied == 1);
    CHECK(tree.elements[icon - 1].properties["Foreground"].text == "#FF000000");
}

TEST_CASE(Engine_ReportsADictionaryTheInterfaceRefuses) {
    MemoryFiles files;
    files.files["resources.xaml"] = "<ResourceDictionary>REFUSE</ResourceDictionary>";
    files.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0A84FF\n";
    th::Theme theme = Load(files);
    CHECK(theme.usable);

    FakeTree tree;
    tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF000000");
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(log.str().find("resource dictionary refused") != std::string::npos);
    CHECK(tree.dictionary.empty());
    CHECK(tree.resources["AccentFillColorDefaultBrush"].text == "#FF0A84FF");

    // Read once, not at each pass, until the file changes.
    CHECK(engine.Apply(theme, tree).refused == report.refused);
    CHECK(tree.dictionarySets == 1);
    files.files["resources.xaml"] = "<ResourceDictionary><X x:Key=\"AccentFillColorDefaultBrush\"/></ResourceDictionary>";
    engine.Apply(Load(files), tree);
    CHECK(tree.dictionarySets == 2);
    CHECK(!tree.dictionary.empty());
    files.files.erase("resources.xaml");
    engine.Apply(Load(files), tree);
    CHECK(tree.dictionary.empty());
}

TEST_CASE(Theme_ContentAndDecorPropertiesStayOnBeforeAndAfter) {
    MemoryFiles files;
    files.files["dance.gif"] = "GIF89a";
    files.files["user.css"] =
        "Grid { content: url(dance.gif); }\n"
        "Grid::after { content: url(dance.gif); width: 48px; font-size: 12px; }\n"
        "Grid::after:hover { opacity: 1; }\n";
    th::Theme theme = Load(files);

    CHECK(!ProblemContaining(theme, "line 1: \"content\" only applies to ::before and ::after").empty());
    CHECK(!ProblemContaining(theme, "line 2: \"font-size\" does not apply to ::after").empty());
    CHECK(!ProblemContaining(theme, "line 3:").empty());
    const th::Assignment* width = AssignmentFor(theme, "Grid::after", "Width");
    CHECK(width && width->selector.pseudo == th::PseudoElement::After);
    CHECK(AssignmentFor(theme, "Grid::after", "Content"));
    CHECK(!AssignmentFor(theme, "Grid", "Content"));
}

TEST_CASE(Theme_ALayerOfBeforeOrAfterTakesABlurUpTo35Pixels) {
    MemoryFiles files;
    files.files["user.css"] =
        "Grid::before { content: artwork cover; filter: blur(35px); opacity: 0.5; }\n"
        "Border { filter: blur(20px); }\n"
        "Border#Pane { filter: blur(20.5px); }\n"
        "Grid::after { content: artwork; filter: blur(35.5px); }\n";
    th::Theme theme = Load(files);

    const th::Assignment* layer = AssignmentFor(theme, "Grid::before", "Blur");
    CHECK(layer && layer->value.text == "35");
    CHECK(AssignmentFor(theme, "Grid::before", "Opacity"));
    CHECK(AssignmentFor(theme, "Border", "Blur"));
    CHECK(!AssignmentFor(theme, "Border#Pane", "Blur"));
    CHECK(!ProblemContaining(theme, "line 3: blur outside 0 to 20 px").empty());
    CHECK(!AssignmentFor(theme, "Grid::after", "Blur"));
    CHECK(!ProblemContaining(theme, "line 4:").empty());
}

namespace {

// Page > Grid#Bar (a panel) and Border#Hide (not a panel), with a GIF in the theme folder.
struct DecorPage {
    FakeTree tree;
    th::NodeId bar = 0;
    MemoryFiles files;
    std::ostringstream log;
    ampify::Journal journal{log, [] { return std::string("00:00:00.000"); }};
    th::ThemeEngine engine{journal};

    DecorPage() {
        tree.Add(-1, "Page", "");
        bar = tree.Add(0, "Grid", "Bar", {{"Background", Brush("#FF0000FF")}});
        tree.elements[bar - 1].info.panel = true;
        tree.Add(0, "Border", "Hide", {{"Background", Brush("#FF000000")}});
        files.files["dance.gif"] = "GIF89a";
    }

    th::Theme Css(const char* css) {
        files.files["user.css"] = css;
        return Load(files);
    }

    const th::Decor* After() {
        auto it = tree.decors.find({bar, th::PseudoElement::After});
        return it == tree.decors.end() ? nullptr : &it->second;
    }
};

}  // namespace

TEST_CASE(Engine_PutsADecorInAPanelOnceAndTakesItOff) {
    DecorPage page;
    th::Theme theme = page.Css("#Bar::after { content: url(dance.gif); width: 48px; opacity: 0.8; }\n"
                               "#Bar::before { content: url(dance.gif) fill; }\n");

    th::ThemeEngine::Report first = page.engine.Apply(theme, page.tree);
    CHECK(first.applied == 2);
    CHECK(first.refused == 0);
    CHECK(page.tree.decors.size() == 2);
    const th::Decor* after = page.After();
    CHECK(after && after->image == "C:/themes/test/dance.gif");
    CHECK(after && after->properties.size() == 2);  // Opacity and Width, the content apart
    CHECK((page.tree.decors[{page.bar, th::PseudoElement::Before}].image == "C:/themes/test/dance.gif|Fill"));
    CHECK(page.engine.OriginalCount() == 2);

    // The three-second passes find it in place and insert nothing more.
    th::ThemeEngine::Report second = page.engine.Apply(theme, page.tree);
    CHECK(second.applied == 0);
    CHECK(second.unchanged == 2);
    CHECK(page.tree.decorsInserted == 2);

    page.engine.Restore(page.tree);
    CHECK(page.tree.decors.empty());
    CHECK(page.engine.OriginalCount() == 0);
    CHECK(page.log.str().find("Decor: Grid#Bar::after = C:/themes/test/dance.gif") != std::string::npos);
    CHECK(page.log.str().find("Theme removed: 2 value(s) restored") != std::string::npos);
}

// The progress bar recipe of docs/themes/format.md: an image in the column of the slider's hidden thumb, right after the
// played part, which Apple's Slider widens as the song plays. Negative margins keep the column's width at zero.
TEST_CASE(Engine_PutsAnImageInTheScrubbersThumbColumn) {
    DecorPage page;
    // The line gets room for the image (RoomInFixedSlots): 18 high, moved 12 down.
    th::NodeId scrubber = page.tree.Add(0, "ScrubberControl", "LCDScrubber",
                                        {{"Height", {th::ValueKind::Length, "6"}},
                                         {"RenderTransform", {th::ValueKind::Opaque, "handle:1"}}});
    th::NodeId root = page.tree.Add(static_cast<int>(scrubber) - 1, "Grid", "");
    th::NodeId track = page.tree.Add(static_cast<int>(root) - 1, "Grid", "HorizontalTemplate");
    page.tree.elements[track - 1].info.panel = true;
    th::Theme theme = page.Css(
        ".scrubber Grid#HorizontalTemplate::after {\n"
        "    content: url(dance.gif) contain; grid-column: 1; width: 28px; height: 18px; margin: -8px -14px;\n"
        "}\n");
    CHECK(theme.problems.empty());

    th::ThemeEngine::Report report = page.engine.Apply(theme, page.tree);
    CHECK(report.refused == 0);
    auto it = page.tree.decors.find({track, th::PseudoElement::After});
    CHECK(it != page.tree.decors.end());
    if (it == page.tree.decors.end()) return;
    std::map<std::string, std::string> values;
    for (const auto& [property, value] : it->second.properties) values[property] = value.text;
    CHECK(values["Grid.Column"] == "1");
    CHECK(values["Margin"] == "-14,-8,-14,-8");
    CHECK(it->second.image == "C:/themes/test/dance.gif|Uniform");
    CHECK(page.tree.Shown(scrubber, "Height").text == "18");
    CHECK(page.tree.Shown(scrubber, "RenderTransform").text == "1,1,0,0,12");
}

// The room follows the image: one taller than what the line's template asks for gets its own height, and the line
// moves down by what it gained, so its first 6 pixels stay where Apple had them.
TEST_CASE(Engine_GivesATallImageOnTheLineItsOwnHeight) {
    DecorPage page;
    th::NodeId scrubber = page.tree.Add(0, "ScrubberControl", "LCDScrubber",
                                        {{"Height", {th::ValueKind::Length, "6"}},
                                         {"RenderTransform", {th::ValueKind::Opaque, "handle:1"}}});
    th::NodeId track = page.tree.Add(static_cast<int>(scrubber) - 1, "Grid", "HorizontalTemplate");
    page.tree.elements[track - 1].info.panel = true;
    th::Theme theme = page.Css(
        "ScrubberControl#LCDScrubber Grid#HorizontalTemplate::after {\n"
        "    content: url(dance.gif); grid-column: 1; height: 32px; margin: -2px -16px 0;\n"
        "}\n");
    CHECK(theme.problems.empty());

    page.engine.Apply(theme, page.tree);
    CHECK(page.tree.Shown(scrubber, "Height").text == "30");
    CHECK(page.tree.Shown(scrubber, "RenderTransform").text == "1,1,0,0,24");
}

TEST_CASE(Engine_KeepsTheLinesHeightAThemeGivesUnderAnImage) {
    DecorPage page;
    th::NodeId scrubber = page.tree.Add(0, "ScrubberControl", "LCDScrubber",
                                        {{"Height", {th::ValueKind::Length, "6"}},
                                         {"RenderTransform", {th::ValueKind::Opaque, "handle:1"}}});
    th::NodeId track = page.tree.Add(static_cast<int>(scrubber) - 1, "Grid", "HorizontalTemplate");
    page.tree.elements[track - 1].info.panel = true;
    th::Theme theme = page.Css(
        ".scrubber Grid#HorizontalTemplate::after { content: url(dance.gif); height: 40px; }\n"
        "ScrubberControl#LCDScrubber { height: 24; }\n");

    page.engine.Apply(theme, page.tree);
    CHECK(page.tree.Shown(scrubber, "Height").text == "24");
    CHECK(page.tree.Shown(scrubber, "RenderTransform").text == "handle:1");
}

TEST_CASE(Engine_RefusesADecorOnAnElementThatIsNotAPanel) {
    DecorPage page;
    th::Theme theme = page.Css("#Hide::after { content: url(dance.gif); }\n");

    th::ThemeEngine::Report report = page.engine.Apply(theme, page.tree);
    CHECK(report.refused == 1);
    CHECK(page.tree.decors.empty());
    CHECK(page.log.str().find("Refused: \"#Hide::after\": ::after needs a panel (Grid, StackPanel...); Border#Hide is "
                              "a Border") != std::string::npos);
}

TEST_CASE(Engine_UpdatesADecorInPlaceAndRemovesItWithContentNone) {
    DecorPage page;
    page.engine.Apply(page.Css("#Bar::after { content: url(dance.gif); width: 48px; }"), page.tree);
    page.engine.Apply(page.Css("#Bar::after { content: url(dance.gif); width: 64px; }"), page.tree);
    CHECK(page.tree.decorsInserted == 1);  // the same image, changed
    const th::Decor* after = page.After();
    CHECK(after && after->properties.size() == 1 && after->properties[0].second.text == "64");

    th::ThemeEngine::Report none = page.engine.Apply(page.Css("#Bar::after { content: none; width: 64px; }"), page.tree);
    CHECK(none.applied == 1);
    CHECK(page.tree.decors.empty());
    CHECK(page.engine.OriginalCount() == 0);

    // No content at all inserts nothing either.
    page.engine.Apply(page.Css("#Bar::after { width: 64px; }"), page.tree);
    CHECK(page.tree.decors.empty());
}

TEST_CASE(Snippets_TheDisplayEqualizerLoadsWithoutProblems) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "display-equalizer";
    th::FolderFiles files(folder);
    th::Theme snippet = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr);

    CHECK(snippet.usable);
    for (const std::string& problem : snippet.problems) ampify::test::ReportFailure(__FILE__, __LINE__, problem);
    // The GIF first, for the versions of Ampify that do not know bars(); the bars come later in the rule and win.
    std::vector<std::string> contents;
    for (const th::Assignment& assignment : snippet.assignments) {
        if (assignment.selector.text == ".lcd::before" && assignment.property == "Content") contents.push_back(assignment.value.text);
    }
    CHECK(contents.size() == 2);
    CHECK(contents.size() == 2 && contents[0].ends_with("/images/dance.gif") && contents[1] == "bars:10");
}

TEST_CASE(Snippets_TheMovingBackgroundDrawsApplesImmersionBackgroundWithTheArtworkAsFallback) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "album-colors";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.settings = {{"moving-background", "true"}};
    th::Theme snippet = th::LoadSnippet("album-colors", folder.generic_string(), files, nullptr, options);

    CHECK(snippet.usable);
    for (const std::string& problem : snippet.problems) ampify::test::ReportFailure(__FILE__, __LINE__, problem);
    // The artwork first, for the versions of Ampify that do not know immersion; Apple's background comes later and wins.
    std::vector<std::string> contents;
    for (const th::Assignment& assignment : snippet.assignments) {
        if (assignment.selector.text == ".window::before" && assignment.property == "Content") {
            contents.push_back(assignment.value.text);
        }
    }
    CHECK(contents.size() == 2 && contents[0] == "artwork:|UniformToFill" && contents[1] == th::kImmersionContent);
}

TEST_CASE(Snippets_ArtworkColoursPaintNoPageWithTheReachOff) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "album-colors";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.settings = {{"reach", "Off"}, {"strength", "Medium"}};
    th::Theme off = th::LoadSnippet("album-colors", folder.generic_string(), files, nullptr, options);
    CHECK(AssignmentFor(off, ".list-page", "Background") == nullptr);

    options.settings = {{"reach", "Fade"}, {"strength", "Medium"}};
    th::Theme fade = th::LoadSnippet("album-colors", folder.generic_string(), files, nullptr, options);
    CHECK(AssignmentFor(fade, ".list-page", "Background") != nullptr);
}

TEST_CASE(Snippets_ArtworkColoursGlowOnTheGlassOfCupertino) {
    const std::filesystem::path themes = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes";
    th::FolderFiles themeFiles(themes / "cupertino");
    th::LoadOptions options;
    options.settings = {{"bar-position", "Bottom"}, {"glow", "Bar"}};
    th::Theme cupertino = th::LoadTheme("cupertino", (themes / "cupertino").generic_string(), themeFiles, options);
    const std::filesystem::path folder = themes / "snippets" / "album-colors";
    th::FolderFiles files(folder);
    th::Theme over = th::LoadSnippet("album-colors", folder.generic_string(), files, &cupertino, options);
    const th::Assignment* halo = AssignmentFor(over, ".playbar::before", "Content");
    CHECK(halo && halo->value.text == "artwork:|UniformToFill");

    th::Theme alone = th::LoadSnippet("album-colors", folder.generic_string(), files, nullptr, options);
    const th::Assignment* none = AssignmentFor(alone, ".playbar::before", "Content");
    CHECK(none && none->value.text.empty());
}

TEST_CASE(Snippets_ASnippetReadsItsOwnSettings) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "display-equalizer";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.settings = {{"position", "On the artwork"}, {"bars", "16"}, {"colour", "White"}};
    th::Theme snippet = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);

    CHECK(snippet.usable);
    for (const std::string& problem : snippet.problems) ampify::test::ReportFailure(__FILE__, __LINE__, problem);
    const th::Assignment* bars = AssignmentFor(snippet, ".lcd::after", "Content");
    CHECK(bars && bars->value.text == "bars:16");
    const th::Assignment* colour = AssignmentFor(snippet, ".lcd::after", "Foreground");
    CHECK(colour && colour->value.text == "#FFFFFFFF");
    const th::Assignment* hidden = AssignmentFor(snippet, ".lcd::before", "Visibility");
    CHECK(hidden != nullptr);
}

TEST_CASE(Snippets_ReadTheThemesAccentByName) {
    MemoryFiles snippet;
    snippet.files["user.css"] = ".scrubber { color: var(--accent, #FFFA2D48); }\n";
    MemoryFiles plain;
    plain.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 4FD1FF\n";
    th::Theme theme = Load(plain);
    CHECK(Assigned(th::LoadSnippet("s", "", snippet, &theme, {}), ".scrubber", "Foreground") == "#FF4FD1FF");
    CHECK(Assigned(th::LoadSnippet("s", "", snippet, nullptr, {}), ".scrubber", "Foreground") == "#FFFA2D48");

    // The name a theme gives itself wins.
    plain.files["user.css"] = ":root { --accent: #FF00FF00; }\n";
    theme = Load(plain);
    CHECK(Assigned(th::LoadSnippet("s", "", snippet, &theme, {}), ".scrubber", "Foreground") == "#FF00FF00");
}

TEST_CASE(Snippets_TheEqualizerTakesItsShapeHeightAndOpacity) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "display-equalizer";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.settings = {{"position", "Whole playback bar"}, {"shape", "Line"}, {"height", "60"}, {"opacity", "50"}};
    th::Theme bar = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);
    for (const std::string& problem : bar.problems) ampify::test::ReportFailure(__FILE__, __LINE__, problem);
    CHECK(Assigned(bar, ".playbar::before", "Content") == "bars:24:line:60");  // more over that width
    CHECK(Assigned(bar, ".playbar::before", "Opacity") == "0.1");
    CHECK(AssignmentFor(bar, ".lcd::before", "Visibility") != nullptr);

    // Every shape in every place loads without a problem, and a ring always gets a square.
    for (std::string_view position : {"Display, right", "Display, left", "Across the display", "On the artwork",
                                      "Whole playback bar", "Page background"}) {
        for (std::string_view shape : {"Bars", "Line", "Circle", "Mirror"}) {
            options.settings = {{"position", std::string(position)}, {"shape", std::string(shape)}};
            th::Theme snippet = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);
            CHECK(snippet.usable && snippet.problems.empty());
        }
    }
    // White turns to dark ink on a light scheme, where it vanished.
    options.settings = {{"colour", "White"}};
    th::Theme white = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);
    bool ink = false;
    for (const th::Assignment& assignment : white.assignments) {
        ink = ink || (assignment.selector.text == ".lcd::before" && assignment.property == "Foreground" &&
                      assignment.media && assignment.value.text == "#D91C1C21");
    }
    CHECK(ink);
    CHECK(Assigned(white, ".lcd::before", "Foreground") == "#D91C1C21");  // last in the file: it wins where it applies

    options.settings = {{"shape", "Circle"}};
    th::Theme ring = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);
    CHECK(Assigned(ring, ".lcd::before", "Width") == Assigned(ring, ".lcd::before", "Height"));
    CHECK(Assigned(ring, ".lcd::before", "Content") == "bars:10:circle:100");

    // Thin bars by default, as since Ampify 1.3; thick ones, as before, when chosen, in every place.
    options.settings = {};
    th::Theme thin = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);
    CHECK(Assigned(thin, ".lcd::before", "Content") == "bars:10");
    options.settings = {{"thickness", "Thick"}, {"position", "On the artwork"}};
    th::Theme thick = th::LoadSnippet("display-equalizer", folder.generic_string(), files, nullptr, options);
    CHECK(thick.problems.empty());
    CHECK(Assigned(thick, ".lcd::after", "Content") == "bars:10:bars:100:thick");
}

TEST_CASE(Snippets_ProgressLineMascotComesSmallOrLarge) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "progress-line";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    const char* mascot = ".scrubber Grid#HorizontalTemplate::after";
    options.settings = {{"mascot", "Cat"}};
    th::Theme small = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(small.problems.empty());
    CHECK(Assigned(small, mascot, "RenderTransform") == "1,1,0,0,0");
    CHECK(Assigned(small, mascot, "Transition") == "transform:200");

    options.settings["mascot-size"] = "Large";
    th::Theme large = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(Assigned(large, mascot, "RenderTransform") == "1.27,1.27,0,0,0");

    // No mascot, no image: the size alone makes none.
    options.settings = {{"mascot-size", "Large"}};
    th::Theme none = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(AssignmentFor(none, mascot, "RenderTransform") == nullptr);
}

TEST_CASE(Snippets_DeclutterHidesTheAccountNameOnlyWhenAsked) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "declutter";
    th::FolderFiles files(folder);
    th::Theme off = th::LoadSnippet("declutter", folder.generic_string(), files, nullptr);
    CHECK(AssignmentFor(off, ".account-name", "Visibility") == nullptr);

    th::LoadOptions options;
    options.settings = {{"account-name", "true"}};
    th::Theme on = th::LoadSnippet("declutter", folder.generic_string(), files, nullptr, options);
    const th::Assignment* hidden = AssignmentFor(on, ".account-name", "Visibility");
    CHECK(hidden && hidden->value.text == "Collapsed");
}

TEST_CASE(Snippets_ProgressLineLeavesTheVolumeSliderAloneByDefault) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "progress-line";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.settings = {{"custom-thickness", "true"}, {"thickness", "5"}, {"volume", "4"}};
    auto volumeRules = [&](const th::Theme& theme) {
        int count = 0;
        for (const th::Assignment& assignment : theme.assignments) {
            if (assignment.selector.text.find(".volume-slider") != std::string::npos) count++;
        }
        return count;
    };
    th::Theme byDefault = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(AssignmentFor(byDefault, ".scrubber Rectangle#HorizontalTrackRect", "Height") != nullptr);
    CHECK(volumeRules(byDefault) == 0);

    options.settings["custom-volume"] = "true";
    th::Theme chosen = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(volumeRules(chosen) > 0);
}

// The line's template centres the track in a row at least 4 high, 3 below its top, and the 6-pixel control clips the
// rest: a 6-pixel track showed 3 rows and a 3-pixel one 2 (measured at 100%). The control grows upwards, so the line's
// bottom stays where Apple's is, to the template's foot, 3 under the track's row, moved down by those 3: the thumb and
// Ampify's marker under the pointer show whole. 1 and 2 pixels fit already, and keep Apple's slot.
TEST_CASE(Snippets_ProgressLineGivesAThickLineItsWholeHeight) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "progress-line";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    for (int thickness = 1; thickness <= 6; ++thickness) {
        options.settings = {{"custom-thickness", "true"}, {"thickness", std::to_string(thickness)}};
        th::Theme snippet = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
        const th::Assignment* height = AssignmentFor(snippet, ".scrubber", "Height");
        const char* expected[] = {nullptr, nullptr, "10", "10", "11", "12"};
        const th::Assignment* moved = AssignmentFor(snippet, ".scrubber", "RenderTransform");
        if (!expected[thickness - 1]) {
            CHECK(height == nullptr);
            CHECK(moved == nullptr);
        } else {
            CHECK(height && height->value.text == expected[thickness - 1]);
            CHECK(moved && moved->value.text == "1,1,0,0,3");
        }
    }
}

// The thicker line rises above Apple's (its bottom kept): the times set just above it rise as much, else the default
// 5-pixel line covered their foot, with the bar at the top where Apple shows them above the line.
TEST_CASE(Snippets_ProgressLineLiftsTheTimesOverAThickLine) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "progress-line";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    const char* expected[] = {"ABSENT", "ABSENT", "1,1,0,0,-2", "1,1,0,0,-2", "1,1,0,0,-3", "1,1,0,0,-4"};
    for (int thickness = 1; thickness <= 6; ++thickness) {
        options.settings = {{"custom-thickness", "true"}, {"thickness", std::to_string(thickness)}};
        th::Theme snippet = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
        CHECK(Assigned(snippet, ".current-time", "RenderTransform") == expected[thickness - 1]);
        CHECK(Assigned(snippet, ".duration", "RenderTransform") == expected[thickness - 1]);
    }

    options.settings = {{"custom-thickness", "true"}, {"thickness", "5"}, {"mascot", "Note"}};
    th::Theme mascot = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(Assigned(mascot, ".current-time", "RenderTransform") == "1,1,0,0,-3");

    // At the bottom the times sit on the artist's line, and in the centred bar beside the line: they stay.
    options.settings = {{"custom-thickness", "true"}, {"thickness", "5"}};
    for (const char* place : {"bottom", "centred"}) {
        options.playbar = place;
        th::Theme away = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
        CHECK(Assigned(away, ".duration", "RenderTransform") == "ABSENT");
    }

    // Under no theme, Ampify's own bottom layout tells where the bar is once the layers are composed.
    options.playbar = "bottom";
    auto line = std::make_shared<const th::Theme>(
        th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options));
    std::optional<th::Theme> layout = th::LoadPlaybarLayout(nullptr, options);
    CHECK(layout.has_value());
    th::Theme composed = th::ComposeTheme(nullptr, {line}, layout ? &*layout : nullptr);
    CHECK(Assigned(composed, ".scrubber", "Height") == "11");
    CHECK(Assigned(composed, ".duration", "RenderTransform") == "ABSENT");
    options.playbar = "top";
    auto atTop = std::make_shared<const th::Theme>(
        th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options));
    CHECK(Assigned(th::ComposeTheme(nullptr, {atTop}, nullptr), ".duration", "RenderTransform") == "1,1,0,0,-3");
}

// Apple's line template is 10 high for a 3-pixel track: 3, the track's row of 4, 3. Its thumb, a 4 by 8 block Apple
// shows while the pointer is over the song, spans all 10, and Ampify's marker under the pointer stands 3 over and 3
// under the line. A slot grown only to the track's foot, 7, cut the foot of both: it grows to 10, moved down 3, the
// track's foot where it was. Apple's own track keeps Apple's slot, clip and all.
TEST_CASE(Theme_AGrownLineHoldsItsThumb) {
    MemoryFiles thicker;
    thicker.files["user.css"] = ".scrubber { track-height: 3; }\n";
    th::Theme loaded = Load(thicker);
    CHECK(Assigned(loaded, ".scrubber", "Height") == "10");
    CHECK(Assigned(loaded, ".scrubber", "RenderTransform") == "1,1,0,0,3");

    MemoryFiles drawn;
    drawn.files["user.css"] = ".scrubber Rectangle#HorizontalTrackRect { height: 6; }\n";
    CHECK(Assigned(Load(drawn), ".scrubber", "Height") == "12");
    CHECK(Assigned(Load(drawn), ".scrubber", "RenderTransform") == "1,1,0,0,3");

    MemoryFiles apples;
    apples.files["user.css"] = ".scrubber { track-height: 2; }\n";
    CHECK(Assigned(Load(apples), ".scrubber", "Height") == "ABSENT");
    CHECK(Assigned(Load(apples), ".scrubber", "RenderTransform") == "ABSENT");
}

TEST_CASE(Theme_AThickTrackUnderAnImageKeepsTheLinesBottom) {
    const char* mascot = ".scrubber Grid#HorizontalTemplate::after { content: url(\"cat.gif\"); grid-column: 1; }\n";
    MemoryFiles theme;
    theme.files["cat.gif"] = "GIF89a";
    theme.files["user.css"] = std::string(mascot) + ".scrubber { track-height: 6; }\n";
    th::Theme loaded = Load(theme);
    CHECK(Assigned(loaded, ".scrubber", "Height") == "18");
    CHECK(Assigned(loaded, ".scrubber", "RenderTransform") == "1,1,0,0,9");

    MemoryFiles track;
    track.files["user.css"] = ".scrubber { track-height: 5; }\n";
    CHECK(Assigned(Load(track), ".scrubber", "Height") == "11");
    CHECK(Assigned(Load(track), ".scrubber", "RenderTransform") == "1,1,0,0,3");
    CHECK(Assigned(Load(track), ".duration", "RenderTransform") == "1,1,0,0,-3");

    // A theme that moves the times itself keeps its own place for them.
    MemoryFiles own;
    own.files["user.css"] = ".scrubber { track-height: 5; }\n.duration { transform: translateY(-8px); }\n";
    CHECK(Assigned(Load(own), ".duration", "RenderTransform") == "1,1,0,0,-8");
    CHECK(Assigned(Load(own), ".current-time", "RenderTransform") == "1,1,0,0,-3");
}

TEST_CASE(Theme_BarsContentTakesACountAndAColour) {
    MemoryFiles files;
    files.files["user.css"] =
        "#A::after { content: bars(); }\n"
        "#B::after { content: bars( 24 ); color: #FF102030; }\n"
        "#C::after { content: bars(1); }\n"
        "#D::after { content: bars(40); }\n"
        "#E::after { content: bars(six); }\n";
    th::Theme theme = Load(files);

    const th::Assignment* a = AssignmentFor(theme, "#A::after", "Content");
    CHECK(a && a->value.text == "bars:12");
    const th::Assignment* b = AssignmentFor(theme, "#B::after", "Content");
    CHECK(b && b->value.text == "bars:24");
    const th::Assignment* colour = AssignmentFor(theme, "#B::after", "Foreground");
    CHECK(colour && colour->value.text == "#FF102030");
    CHECK(!ProblemContaining(theme, "line 3: bars() takes a whole number of bars from 2 to 32").empty());
    CHECK(!ProblemContaining(theme, "line 4: bars() takes").empty());
    CHECK(!ProblemContaining(theme, "line 5: bars() takes").empty());
}

TEST_CASE(Theme_BarsContentTakesAShapeAndAHeight) {
    MemoryFiles files;
    files.files["user.css"] =
        "#A::after { content: bars(10, Line); }\n"
        "#B::after { content: bars(16, 60%, circle); }\n"
        "#C::after { content: bars(8, mirror, 100%); }\n"
        "#D::after { content: bars(12, bars, 45.4%); }\n"
        "#E::after { content: bars(12, wave); }\n"
        "#F::after { content: bars(12, line, 5%); }\n"
        "#G::after { content: bars(12, line, circle); }\n"
        "#H::after { content: bars(12, line, 50%, 50%); }\n"
        "#I::after { content: bars(12, bars, 100%, Thick); }\n"
        "#J::after { content: bars(12, thin); }\n"
        "#K::after { content: bars(12, thin, thick); }\n";
    th::Theme theme = Load(files);

    CHECK(Assigned(theme, "#A::after", "Content") == "bars:10:line:100");
    CHECK(Assigned(theme, "#B::after", "Content") == "bars:16:circle:60");
    CHECK(Assigned(theme, "#C::after", "Content") == "bars:8:mirror:100");
    CHECK(Assigned(theme, "#D::after", "Content") == "bars:12:bars:45");
    CHECK(Assigned(theme, "#I::after", "Content") == "bars:12:bars:100:thick");
    CHECK(Assigned(theme, "#J::after", "Content") == "bars:12");  // thin is the default: as before widths
    CHECK(!ProblemContaining(theme, "line 11: bars() takes").empty());
    for (int line = 5; line <= 8; line++) {
        CHECK(!ProblemContaining(theme, "line " + std::to_string(line) + ": bars() takes").empty());
    }
}

TEST_CASE(Theme_BarsContentReadsBackWhatItWrote) {
    for (th::BarShape shape : {th::BarShape::Bars, th::BarShape::Line, th::BarShape::Circle, th::BarShape::Mirror}) {
        th::BarsContent bars{24, shape, 70};
        CHECK(th::ReadBarsContent(th::WriteBarsContent(bars)) == bars);
        bars.thick = true;
        CHECK(th::ReadBarsContent(th::WriteBarsContent(bars)) == bars);
    }
    CHECK(!th::ReadBarsContent("bars:12:bars:100:wide"));
    CHECK(th::WriteBarsContent({12, th::BarShape::Bars, 100}) == "bars:12");  // as before shapes, for saved themes
    CHECK(th::ReadBarsContent("bars:12") == th::BarsContent{});
    CHECK(!th::ReadBarsContent("bars:12:line"));
    CHECK(!th::ReadBarsContent("bars:12:wave:50"));
    CHECK(!th::ReadBarsContent("C:/theme/bars.png"));
}

// A Fluent key the theme does not define is Apple Music's own colour for it: a snippet with no theme still works.
TEST_CASE(Engine_TakesAppleMusicsColourForAKeyTheThemeLeaves) {
    DecorPage page;
    th::NodeId text = page.tree.Add(0, "TextBlock", "Title", {{"Foreground", Brush("#FFFFFFFF")}});
    th::Theme theme = page.Css("TextBlock#Title { color: $accentfillcolordefaultbrush; }\n"
                               "#Bar::after { content: bars(4); color: $AccentFillColorDefaultBrush; }\n");
    CHECK(ProblemContaining(theme, "[colors]").empty());
    page.tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF0A84FF");

    th::ThemeEngine::Report report = page.engine.Apply(theme, page.tree);
    CHECK(report.refused == 0);
    CHECK(page.tree.Shown(text, "Foreground").text == "#FF0A84FF");
    const th::Decor* after = page.After();
    CHECK(after && after->properties.size() == 1 && after->properties[0].second == Brush("#FF0A84FF"));
    CHECK(page.engine.Apply(theme, page.tree).applied == 0);  // settled

    // Apple's colour changes (another accent, light and dark): the next pass follows it.
    page.tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF30D158");
    page.engine.Apply(theme, page.tree);
    CHECK(page.tree.Shown(text, "Foreground").text == "#FF30D158");

    // A key the app does not hold is refused, and a name that is no Fluent key stays a problem of the file.
    page.tree.resources.erase("AccentFillColorDefaultBrush");
    page.engine.Rearm();
    page.engine.Apply(theme, page.tree);
    CHECK(page.log.str().find("Apple Music has no colour AccentFillColorDefaultBrush") != std::string::npos);
    CHECK(!ProblemContaining(page.Css("TextBlock { color: $NotAKey; }"), "is not in [colors]").empty());
    CHECK(!ProblemContaining(page.Css("Grid { background: linear-gradient(#000, $AccentColor); }"), "a gradient")
               .empty());
}

TEST_CASE(Engine_ForgetsTheDecorOfAPanelThatWentAway) {
    DecorPage page;
    th::Theme theme = page.Css("#Bar::after { content: url(dance.gif); }");
    page.engine.Apply(theme, page.tree);
    page.tree.Remove(page.bar);
    page.engine.Apply(theme, page.tree);
    CHECK(page.engine.OriginalCount() == 0);
}

TEST_CASE(Library_ListsOnlyFoldersWithThemeFiles) {
    ampify::test::ScratchDir rootDir("library");
    std::string root = rootDir.string();
    std::filesystem::path base(root);
    std::filesystem::create_directories(base / "midnight");
    std::filesystem::create_directories(base / "empty");
    std::filesystem::create_directories(base / "css");
    { std::ofstream(base / "midnight" / "colors.ini") << "[Base]\n"; }
    { std::ofstream(base / "css" / "user.css") << "Page {}\n"; }

    std::vector<std::string> folders = th::ListThemeFolders(base);
    CHECK(folders.size() == 2);
    if (folders.size() == 2) {
        CHECK(folders[0] == "css");
        CHECK(folders[1] == "midnight");
    }
    std::filesystem::remove_all(base);
}

TEST_CASE(Library_SignatureChangesWhenAFileChanges) {
    ampify::test::ScratchDir rootDir("signature");
    std::string root = rootDir.string();
    std::filesystem::path folder(root);
    { std::ofstream(folder / "colors.ini") << "[Base]\nA = 111111\n"; }
    std::string before = th::FolderSignature(folder);

    { std::ofstream(folder / "colors.ini") << "[Base]\nA = 1111111111\n"; }
    CHECK(th::FolderSignature(folder) != before);

    std::string current = th::FolderSignature(folder);
    th::ChangeWatcher watcher([&] { return th::FolderSignature(folder); });
    CHECK(!watcher.Poll());  // the first poll only records the baseline
    CHECK(!watcher.Poll());
    { std::ofstream(folder / "user.css") << "Page { background: #FFF; }\n"; }
    CHECK(watcher.Poll());
    CHECK(!watcher.Poll());
    CHECK(current != th::FolderSignature(folder));
    std::filesystem::remove_all(folder);
}

TEST_CASE(Settings_ThemeKeysRoundTrip) {
    ampify::Settings settings;
    th::ThemeSettings value;
    value.active = "midnight";
    value.scheme = "Dark";
    value.liveReload = false;
    value.inspect = true;
    th::WriteThemeSettings(settings, value);

    th::ThemeSettings back = th::ReadThemeSettings(settings);
    CHECK(back.active == "midnight");
    CHECK(back.scheme == "Dark");
    CHECK(!back.liveReload);
    CHECK(back.inspect);

    th::WriteThemeSettings(settings, th::ThemeSettings{});
    CHECK(th::ReadThemeSettings(settings).active.empty());
    CHECK(th::ReadThemeSettings(settings).liveReload);  // default on
}

TEST_CASE(Inspector_SuggestsASelectorThatMatchesItsElement) {
    FakeTree tree = MakePage();
    std::vector<th::NodeInfo> nodes = tree.Snapshot();

    CHECK(th::SuggestSelector(nodes, 0) == "Page");
    CHECK(th::SuggestSelector(nodes, 1) == "Grid#Bar");
    CHECK(th::SuggestSelector(nodes, 2) == "Grid#Bar > TextBlock");
    for (int index = 0; index < static_cast<int>(nodes.size()); index++) {
        CHECK(th::Matches(Sel(th::SuggestSelector(nodes, index).c_str()), nodes, index));
    }
}

TEST_CASE(ColourKeys_AreSortedUniqueAndNameTheFluentBrushes) {
    std::span<const std::string_view> keys = th::ColourResourceKeys();
    CHECK(keys.size() > 500);
    CHECK(std::adjacent_find(keys.begin(), keys.end(), [](auto a, auto b) { return a >= b; }) == keys.end());
    CHECK(std::binary_search(keys.begin(), keys.end(), std::string_view("TextFillColorPrimaryBrush")));
    CHECK(std::binary_search(keys.begin(), keys.end(), std::string_view("PaneBackgroundBrush")));
    CHECK(std::binary_search(keys.begin(), keys.end(), std::string_view("ListViewItemBackgroundSelected")));
}

TEST_CASE(Inspector_DumpsResourcesAndElements) {
    FakeTree tree = MakePage();
    tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF0A84FF");

    std::string dump = th::InspectTree(tree);
    CHECK(dump.find("Application resources (1):") != std::string::npos);
    CHECK(dump.find("AccentFillColorDefaultBrush = #FF0A84FF") != std::string::npos);
    CHECK(dump.find("(5 elements)") != std::string::npos);
    CHECK(dump.find("  Grid#Bar  selector: Grid#Bar  Background=#FF0000FF") != std::string::npos);
    CHECK(dump.find("    TextBlock  selector: Grid#Bar > TextBlock") != std::string::npos);

    th::InspectOptions small;
    small.maxLines = 2;
    CHECK(th::InspectTree(tree, small).find("stopped after 2 lines") != std::string::npos);
}

TEST_CASE(Inspector_ShowsTheColourOfAnAppBrushKeptAsAnObject) {
    FakeTree tree;
    tree.Add(-1, "Grid", "LCD", {{"Background", {th::ValueKind::Opaque, "handle:3;#14FFFFFF"}},
                                 {"BorderBrush", {th::ValueKind::Opaque, "handle:4"}}});

    std::string dump = th::InspectTree(tree);
    CHECK(dump.find("Background=#14FFFFFF") != std::string::npos);
    CHECK(dump.find("BorderBrush=present") != std::string::npos);
}

// Glass's progress line is in its accent, so a chosen accent (Orange, the artwork's) reaches it in both schemes.
TEST_CASE(Examples_GlassProgressLineFollowsTheChosenAccent) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "glass";
    for (const char* scheme : {"Dark", "Light"}) {
        th::FolderFiles files(folder);
        th::LoadOptions options;
        options.scheme = scheme;
        options.accent = th::Argb{0xFF, 0xE2, 0x76, 0x39};
        th::Theme theme = th::LoadTheme("glass", folder.generic_string(), files, options);
        CHECK(Assigned(theme, ".scrubber", "Foreground") == "#FFE27639");
        CHECK(Assigned(theme, ".now-playing-indicator", "Foreground") == "#FFE27639");
    }
}

// Palettes gathers the colour families, one scheme each and Catppuccin's light one: each loads alone, without a
// problem, and sets colours.
TEST_CASE(Examples_EveryPaletteLoadsWithoutProblems) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "palettes";
    th::FolderFiles files(folder);
    th::Theme first = th::LoadTheme("palettes", folder.generic_string(), files);
    CHECK(first.schemes.size() == 7);
    for (const std::string& scheme : first.schemes) {
        th::LoadOptions options;
        options.scheme = scheme;
        th::Theme theme = th::LoadTheme("palettes", folder.generic_string(), files, options);
        CHECK(theme.usable);
        for (const std::string& problem : theme.problems) {
            ampify::test::ReportFailure(__FILE__, __LINE__, "palettes " + scheme + " : " + problem);
        }
        CHECK(!theme.resources.empty());
    }
}

// At the top and at the default height, Palettes and Greenroom leave Apple's bar as Apple sizes it; a taller setting
// sets it, less the 8 the content keeps for its own margin.
TEST_CASE(Examples_TopBarKeepsApplesHeightAtTheDefaultHeight) {
    for (const char* name : {"palettes", "greenroom"}) {
        std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / name;
        th::FolderFiles files(folder);
        th::LoadOptions options;
        options.playbar = "top";
        th::Theme atDefault = th::LoadTheme(name, folder.generic_string(), files, options);
        CHECK(atDefault.usable);
        CHECK(Assigned(atDefault, ".playbar", "Height") == "ABSENT");

        options.settings["bar-height"] = "88";
        th::Theme taller = th::LoadTheme(name, folder.generic_string(), files, options);
        CHECK(Assigned(taller, ".playbar", "Height") == "80");
    }
}

namespace {

// What a selector's property gets in a window `width` wide, the sidebar folded or not: the last declaration that holds
// there, as the engine picks between the rules of one selector.
std::string ValueAtWidth(const th::Theme& theme, std::string_view selector, std::string_view property, double width,
                         bool folded = false) {
    std::string value;
    int order = -1;
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.selector.text != selector || assignment.property != property) continue;
        if (assignment.order < order || (assignment.media && !assignment.media->Matches(width, 900, folded))) continue;
        value = assignment.value.text;
        order = assignment.order;
    }
    return value;
}

}  // namespace

// Pinned, the sidebar opens wide (not folded); under the pointer it opens folded. Its header must not move between the
// two (logo, title, pin and "···" 1 to 3 pixels apart under Glass, seen on screen): the same rules hold in both.
TEST_CASE(Examples_SidebarHeaderIsTheSamePinnedAndOpenUnderThePointer) {
    const std::pair<const char*, const char*> placed[] = {
        {".sidebar-column", "Margin"},
        {"ContentControl#PaneHeaderContentBorder > ContentPresenter > Grid > Image", "Margin"},
        {"ContentControl#PaneHeaderContentBorder MenuButton#MoreButton", "Margin"},
        {"ContentControl#PaneHeaderContentBorder MenuButton#MoreButton > Grid#LayoutRoot", "Margin"},
    };
    for (const char* name : {"glass"}) {
        std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / name;
        th::FolderFiles files(folder);
        th::Theme theme = th::LoadTheme(name, folder.generic_string(), files);
        for (const auto& [selector, property] : placed) {
            if (ValueAtWidth(theme, selector, property, 1500) != ValueAtWidth(theme, selector, property, 1500, true)) {
                ampify::test::ReportFailure(__FILE__, __LINE__,
                                            std::string(name) + " : " + selector + " " + property + " moves when pinned");
            }
        }
    }
}

// Cosy has a scheme per hue and one light: each loads alone, without a problem, and its flat sheet takes the page's
// colour for the window.
TEST_CASE(Examples_EveryCosySchemeLoadsWithoutProblems) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cosy";
    th::FolderFiles files(folder);
    th::Theme first = th::LoadTheme("cosy", folder.generic_string(), files);
    CHECK(first.schemes == (std::vector<std::string>{"Dusk", "Night", "Moss", "Linen"}));
    for (const std::string& scheme : first.schemes) {
        th::LoadOptions options;
        options.scheme = scheme;
        th::Theme theme = th::LoadTheme("cosy", folder.generic_string(), files, options);
        CHECK(theme.usable);
        for (const std::string& problem : theme.problems) {
            ampify::test::ReportFailure(__FILE__, __LINE__, "cosy " + scheme + " : " + problem);
        }
    }
    CHECK(Assigned(first, ".window", "Background") == "#FF1F1B21");
}

// Each shipped theme with settings, every setting moved off its default: still no problem, and more or fewer rules.
TEST_CASE(Examples_LoadWithEverySettingChanged) {
    for (const char* name : {"greenroom", "glass", "palettes", "artwork", "cinema", "fluent", "cosy", "cupertino"}) {
        std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / name;
        th::FolderFiles files(folder);
        std::optional<std::string> manifest = files.Read("manifest.json");
        std::vector<ampify::SettingSpec> specs = ampify::DeclaredSettings(manifest.value_or(""));
        CHECK(!specs.empty());
        th::LoadOptions options;
        for (const ampify::SettingSpec& spec : specs) {
            using Type = ampify::SettingSpec::Type;
            options.settings[spec.key] = spec.type == Type::Toggle ? (spec.defaultValue == "true" ? "false" : "true")
                                         : spec.type == Type::Choice ? spec.options.back()
                                         : spec.type == Type::Number ? ampify::ShortestNumberText(spec.min.value_or(0))
                                                                     : "x";
        }
        th::Theme byDefault = th::LoadTheme(name, folder.generic_string(), files);
        th::Theme changed = th::LoadTheme(name, folder.generic_string(), files, options);
        CHECK(changed.usable);
        for (const std::string& problem : changed.problems) {
            ampify::test::ReportFailure(__FILE__, __LINE__, std::string(name) + " : " + problem);
        }
        // A setting adds or removes rules (@setting) or changes values (--setting-<key>), including the :root values the
        // theme service reads itself (--window-material, Fluent's only effect once the bar's place left the themes):
        // any of them shows here. The setting-<key> variables themselves always differ, so they do not count.
        auto written = [](const th::Theme& theme) {
            std::vector<std::string> lines;
            for (const th::Assignment& a : theme.assignments) {
                lines.push_back(a.selector.text + " " + a.property + " " + a.value.text);
            }
            for (const auto& [variable, value] : theme.variables) {
                if (!variable.starts_with("setting-")) lines.push_back("--" + variable + " " + value);
            }
            return lines;
        };
        if (written(changed) == written(byDefault)) {
            ampify::test::ReportFailure(__FILE__, __LINE__, std::string(name) + " : the settings changed no rule");
        }
    }
}

// Cupertino's Apple choice for the page's colour leaves an album's page to Apple: its tint, its mode, its row light
// (#30). Cover carries the colour on to the window around it: the dark scheme paints the page with it too, darkened for
// white words, and the light one keeps Apple's page. None is the plain page.
TEST_CASE(Examples_CupertinoLeavesTheAlbumPageToAppleWhenAsked) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cupertino";
    th::FolderFiles files(folder);
    auto load = [&](const char* wash, const char* scheme = "Light") {
        th::LoadOptions options;
        options.scheme = scheme;
        options.settings["wash"] = wash;
        return th::LoadTheme("cupertino", folder.generic_string(), files, options);
    };
    th::Theme dark = load("Cover", "Dark");
    const th::Assignment* window = AssignmentFor(dark, "#SidebarTintPanel", "Background");
    CHECK(window && window->value.text == "own(1, dark, #FF1E1E1E)");
    CHECK(AssignmentFor(dark, ".list-page > .page-background", "Opacity") != nullptr);
    CHECK(AssignmentFor(dark, ".list-page", "RequestedTheme") != nullptr);

    th::Theme light = load("Cover");
    CHECK(AssignmentFor(light, "#SidebarTintPanel", "Background") != nullptr);
    const th::Assignment* page = AssignmentFor(light, ".list-page > .page-background", "Opacity");
    CHECK(page && page->media && page->media->dark == true);  // the dark scheme's alone
    const th::Assignment* mode = AssignmentFor(light, ".list-page", "RequestedTheme");
    CHECK(mode && mode->media && mode->media->dark == true);  // the dark scheme's alone

    th::Theme plain = load("None");
    CHECK(AssignmentFor(plain, ".list-page > .page-background", "Opacity") != nullptr);
    CHECK(AssignmentFor(plain, "#SidebarTintPanel", "Background") == nullptr);
    CHECK(AssignmentFor(plain, ".list-page", "RequestedTheme") != nullptr);
    CHECK(AssignmentFor(plain, ".track-row:hover", "Background") != nullptr);
    CHECK(AssignmentFor(plain, ".track-list-item", "PointerOverBackground") != nullptr);
    CHECK(AssignmentFor(plain, ".list-page > .page-background", "Margin") == nullptr);
    CHECK(AssignmentFor(plain, ".list-page .list-item", "SelectedBackground") == nullptr);

    th::Theme apple = load("Apple");
    CHECK(apple.usable);
    for (const std::string& problem : apple.problems) ampify::test::ReportFailure(__FILE__, __LINE__, problem);
    CHECK(AssignmentFor(apple, ".list-page > .page-background", "Opacity") == nullptr);
    CHECK(AssignmentFor(apple, "#SidebarTintPanel", "Background") == nullptr);
    CHECK(AssignmentFor(apple, ".list-page", "RequestedTheme") == nullptr);
    CHECK(AssignmentFor(apple, ".track-row:hover", "Background") == nullptr);
    CHECK(AssignmentFor(apple, ".track-list-item", "PointerOverBackground") == nullptr);  // Apple's own row light
    const th::Assignment* top = AssignmentFor(apple, ".list-page > .page-background", "Margin");
    CHECK(top && top->value.text == "0,0,0,0");  // the tint starts at the page's top, not under the window's buttons
    // A band and a selected song that show on a page of either mode.
    CHECK(apple.variables.count("band-background") && apple.variables.at("band-background") == "#14808080");
    const th::Assignment* selected = AssignmentFor(apple, ".list-page .list-item", "SelectedBackground");
    CHECK(selected && selected->value.text == "#26808080");
}

// Cupertino's capsule floats over the pages: they run on to the window's foot, and each page's list ends with room for
// the capsule instead, where a margin under the pages left a band of the window behind it. The lists' scroll bars stop
// above it too, Settings' first page runs under it as well, and a page whose list is not where it was seen keeps the
// margin. The song spans the capsule and its margin is left to Ampify, which puts it between the buttons and the
// toggles: centred in Apple's middle column, it ran under the buttons.
TEST_CASE(Examples_CupertinosPagesRunUnderTheCapsule) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cupertino";
    th::FolderFiles files(folder);
    const std::string scroller = " > Border > ScrollViewer#ScrollViewer";
    const std::vector<std::string> lists{
        ".page-scroll",
        "Grid#FixedGridPageContent > GridView" + scroller,
        "Grid#FixedGroupedGridSectionContent > GridView" + scroller,
        "ListView#FixedListSectionContent" + scroller,
        "Grid#FixedDetailListSectionContent > ListView#List" + scroller,
        "Grid#TracklistPageContent > ListView" + scroller,
        "Grid#FixedGridWithoutHeaderBarPageContent > GridView" + scroller,
    };
    const std::vector<std::string> bars{
        "MainSettingsPage > ScrollViewer",
    };
    const std::vector<std::string> kept{
        "Grid#MainContent > ContentControl > ContentPresenter > Grid:not(#StackedPageContent):not(#FixedListPageContent)"
        ":not(#DataGridPageContent):not(#FixedGridPageContent):not(#FixedGridWithoutHeaderBarPageContent)"
        ":not(#SideBySidePageContent):not(#SingleSectionPageContent):not(#TracklistPageContent)",
        "Grid#StackedPageContent:except(:has(> ListView))",
        "Grid#FixedListPageContent:except(:has(> ListView))",
        "Grid#DataGridPageContent:except(:has(> ListView#DataGridListView))",
        "Grid#FixedGridPageContent:except(:has(> GridView))",
        "Grid#TracklistPageContent:except(:has(> ListView))",
        "Grid#FixedGridWithoutHeaderBarPageContent:except(:has(> GridView))",
        "Grid#SideBySidePageContent:has(> ContentControl:not(#PageHeaderBar) > ContentPresenter > *)"
        ":except(:has(> ContentControl > ContentPresenter > Grid#FixedDetailListSectionContent))",
        "Grid#SingleSectionPageContent:has(> ContentControl:not(#PageHeaderBar) > ContentPresenter > *)"
        ":except(:has(> ContentControl > ContentPresenter > Grid#FixedGroupedGridSectionContent))",
        "Frame#ContentFrame > ContentPresenter > SettingsPage:except(:has(MainSettingsPage))",
    };
    const std::string songsBar =
        "ListView#DataGridListView" + scroller + " > Border#Root > Grid > Grid > ScrollBar#HorizontalScrollBar";
    th::LoadOptions options;
    for (const char* place : {"bottom", "centred"}) {
        options.playbar = place;
        th::Theme theme = th::LoadTheme("cupertino", folder.generic_string(), files, options);
        CHECK(theme.usable);
        for (const std::string& problem : theme.problems) ampify::test::ReportFailure(__FILE__, __LINE__, problem);
        const std::string room = std::string(place) == "centred" ? "104" : "88";
        CHECK(Assigned(theme, ".content", "Margin") == "20,40,10,0");
        // The sidebar a gap from the window's top as from its other edges; the pages stay below the window's buttons.
        CHECK(Assigned(theme, ".sidebar", "Margin") == "10,10,-10,10");
        CHECK(Assigned(theme, ".scrubber", "Height") == "10");  // Ampify's room for the 3-pixel track and its thumb
        CHECK(Assigned(theme, ".scrubber", "RenderTransform") == "1,1,0,0,3");
        CHECK(Assigned(theme, ".lcd", "CornerRadius") == "0,0,0,0");  // a display with no box clips nothing
        for (const std::string& list : lists) {
            const std::string items = list + " > Border#Root > Grid > ScrollContentPresenter > ItemsPresenter";
            const std::string bar = list + " > Border#Root > Grid > Grid > ScrollBar#VerticalScrollBar";
            if (Assigned(theme, items, "Margin") != "0,0,0," + room) {
                ampify::test::ReportFailure(__FILE__, __LINE__, std::string(place) + ": " + items);
            }
            if (Assigned(theme, bar, "Margin") != "0,16,3," + room) {
                ampify::test::ReportFailure(__FILE__, __LINE__, std::string(place) + ": " + bar);
            }
        }
        for (const std::string& scroll : bars) {
            const std::string bar = scroll + " > Border#Root > Grid > Grid > ScrollBar#VerticalScrollBar";
            if (Assigned(theme, bar, "Margin") != "0,16,3," + room) {
                ampify::test::ReportFailure(__FILE__, __LINE__, std::string(place) + ": " + bar);
            }
        }
        CHECK(Assigned(theme, "MainSettingsPage > ScrollViewer > Border#Root > Grid > ScrollContentPresenter > Grid",
                       "Margin") == "0,0,0," + room);
        for (const std::string& page : kept) {
            if (Assigned(theme, page, "Margin") != "0,0,0," + room) {
                ampify::test::ReportFailure(__FILE__, __LINE__, std::string(place) + ": " + page);
            }
        }
        CHECK(Assigned(theme, songsBar, "Margin") == "16,0,16," + room);
    }

    options.playbar = "bottom";
    th::Theme bottom = th::LoadTheme("cupertino", folder.generic_string(), files, options);
    CHECK(Assigned(bottom, ".now-playing", "Grid.Column") == "0");
    CHECK(Assigned(bottom, ".now-playing", "Grid.ColumnSpan") == "4");
    CHECK(Assigned(bottom, ".now-playing", "Width") == "NaN");
    CHECK(Assigned(bottom, ".now-playing", "MaxWidth") == "520");
    CHECK(Assigned(bottom, ".now-playing", "Margin") == "REVERT");  // Ampify's, bottom-bar's given back
    // The line under the title and the artist, from their start to the star's end, its foot level with the artwork's:
    // the display as high as the cover.
    CHECK(Assigned(bottom, ".lcd", "Margin") == "0,3,0,3");
    CHECK(Assigned(bottom, ".lcd > .track-text", "Margin") == "0,1,0,0");  // the text stays put
    CHECK(Assigned(bottom, ".scrubber", "Margin") == "6,0,4,0");
    CHECK(Assigned(bottom, ".lcd-loading", "Margin") == "12,0,8,0");  // the loading line over the same stretch
    // The star follows the title and the badge the artist.
    CHECK(Assigned(bottom, ".audio-badge", "Margin") == "0,0,0,0");
    CHECK(Assigned(bottom, ".lcd StackPanel#RightButtonsAreaGrid", "Margin") == "0,0,0,0");
    CHECK(Assigned(bottom, ".current-time", "Margin") == "0,0,52,0");
    CHECK(Assigned(bottom, ".duration", "Margin") == "0,0,8,0");
    // The placeholder and its cell take the cover's corners.
    CHECK(Assigned(bottom, ".lcd-placeholder", "CornerRadius") == "6,6,6,6");
    CHECK(Assigned(bottom, ".lcd-artwork", "CornerRadius") == "6,6,6,6");
    // The back arrow's round stands inside the sidebar that rose to the window's top; the account row rounds as the
    // rows do, 5 from the sidebar's foot.
    CHECK(Assigned(bottom, ".back-button", "Width") == "30");
    CHECK(Assigned(bottom, ".back-button", "Height") == "30");
    // 8 at the top, 11 at the foot: an assignment holds four values in a thickness's order (left, top, right, bottom).
    CHECK(Assigned(bottom, ".sidebar-footer-items NavigationViewItem", "CornerRadius") == "11,8,8,11");
    CHECK(Assigned(bottom, "ContentControl#PaneHeaderContentBorder MenuButton#MoreButton", "CornerRadius") == "14,14,14,14");
    CHECK(!Assigned(bottom, ".sidebar-footer-items NavigationViewItemPresenter > Grid#LayoutRoot", "RenderTransform").empty());

    // Ampify's top bar draws in the window's top band: the sidebar starts below it while it is on.
    options.topbar = "search";
    th::Theme strip = th::LoadTheme("cupertino", folder.generic_string(), files, options);
    CHECK(Assigned(strip, ".sidebar", "Margin") == "10,40,-10,10");
    options.topbar = "";

    options.playbar = "top";
    th::Theme top = th::LoadTheme("cupertino", folder.generic_string(), files, options);
    CHECK(Assigned(top, ".page-scroll > Border#Root > Grid > ScrollContentPresenter > ItemsPresenter", "Margin") ==
          "ABSENT");
    CHECK(Assigned(top, "Frame#ContentFrame > ContentPresenter > SettingsPage:except(:has(MainSettingsPage))",
                   "Margin") == "ABSENT");
    CHECK(Assigned(top, ".lcd", "CornerRadius") == "8,8,8,8");  // the Mac's display, a box again
}

// The bar layouts hide Apple's logo by its opacity: Apple sets its visibility from what plays, and a visibility given
// back when the layout went (the bar moved to the top) came back as it was before the first song, over the artist.
TEST_CASE(Theme_BottomBarHidesApplesLogoByItsOpacity) {
    MemoryFiles files;
    files.files["user.css"] = "@import \"ampify:bottom-bar\";\n";
    th::Theme theme = Load(files);
    CHECK(Assigned(theme, "NowPlayingControl#LCD Image#Apple", "Opacity") == "0");
    CHECK(Assigned(theme, "NowPlayingControl#LCD Image#Apple", "Visibility") == "ABSENT");
}

// Under the pointer, Apple shows the times at the end of the artist's line: a long album name ran under them. Centred,
// they are at the ends of the progress line and the artist keeps its room.
TEST_CASE(Theme_BottomBarMakesRoomForTheTimesUnderThePointer) {
    const std::string line = ".lcd:hover .track-line:nth-child(2)";
    MemoryFiles files;
    files.files["user.css"] = "@import \"ampify:bottom-bar\";\n";
    th::LoadOptions options;
    options.playbar = "bottom";
    CHECK(Assigned(th::LoadTheme("test", "C:/themes/test", files, options), line, "Margin") == "0,0,84,0");
    options.playbar = "centred";
    CHECK(Assigned(th::LoadTheme("test", "C:/themes/test", files, options), line, "Margin") == "ABSENT");
    files.files["user.css"] = ":root { --times-room: 0; }\n@import \"ampify:bottom-bar\";\n";
    options.playbar = "bottom";
    CHECK(Assigned(th::LoadTheme("test", "C:/themes/test", files, options), line, "Margin") == "0,0,0,0");
}

// Progress line shows the times where a theme hides them: its room for them holds under the pointer too.
TEST_CASE(Snippets_ProgressLineKeepsItsRoomForTheTimesUnderThePointer) {
    const std::filesystem::path folder =
        std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "snippets" / "progress-line";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.playbar = "bottom";
    options.settings["times"] = "Always";
    const th::Theme snippet = th::LoadSnippet("progress-line", folder.generic_string(), files, nullptr, options);
    CHECK(Assigned(snippet, ".track-line:nth-child(2)", "Margin") == "0,0,84,0");
    CHECK(Assigned(snippet, ".lcd:hover .track-line:nth-child(2)", "Margin") == "0,0,84,0");
}

// apple.topbar = search tells themes the strip at the window's top is taken (topbar-room); off, or unset, says nothing.
TEST_CASE(Theme_TopbarRoomFollowsAmpifysTopBar) {
    MemoryFiles files;
    files.files["user.css"] = ".sidebar { margin: var(--topbar-room, 10) 0 0 0; }\n";
    th::LoadOptions options;
    options.topbar = "search";
    th::Theme on = th::LoadTheme("test", "C:/themes/test", files, options);
    CHECK(Assigned(on, ".sidebar", "Margin") == "0,40,0,0");
    options.topbar = "off";
    th::Theme off = th::LoadTheme("test", "C:/themes/test", files, options);
    CHECK(Assigned(off, ".sidebar", "Margin") == "0,10,0,0");
    CHECK(!off.variables.contains("topbar-room"));
}

// On a page as Apple Music 1.1795 builds it, Cupertino's room for its capsule reaches the page's own list and scroll
// bar, and nothing in a shelf that scrolls sideways inside it.
TEST_CASE(Session_CupertinosCapsuleRoomReachesThePageListOnly) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cupertino";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.playbar = "bottom";
    auto theme = std::make_shared<const th::Theme>(th::LoadTheme("cupertino", folder.generic_string(), files, options));

    FakeTree tree;
    const th::Value none{th::ValueKind::Thickness, "0,0,0,0"};
    auto add = [&](int parent, const char* type, const char* name) {
        return static_cast<int>(tree.Add(parent, type, name, {{"Margin", none}})) - 1;
    };
    // A list's template, down to its items and its vertical scroll bar.
    auto scroller = [&](int list, int& items, int& bar) {
        int root = add(add(add(list, "Border", ""), "ScrollViewer", "ScrollViewer"), "Border", "Root");
        int grid = add(root, "Grid", "");
        items = add(add(grid, "ScrollContentPresenter", "ScrollContentPresenter"), "ItemsPresenter", "");
        bar = add(add(grid, "Grid", ""), "ScrollBar", "VerticalScrollBar");
    };
    int page = add(-1, "Grid", "StackedPageContent");
    int items = 0, bar = 0, shelfItems = 0, shelfBar = 0;
    scroller(add(page, "ListView", ""), items, bar);
    int shelf = add(add(items, "StackPanel", "ShelfSectionContent"), "GridView", "ContentGridView");
    scroller(shelf, shelfItems, shelfBar);

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.themeId = "cupertino";
    request.theme = theme;
    request.generation = 1;
    session.Tick(tree, request);

    CHECK(tree.elements[items].properties["Margin"].text == "0,0,0,88");
    CHECK(tree.elements[bar].properties["Margin"].text == "0,16,3,88");
    CHECK(tree.elements[shelfItems].properties["Margin"].text == "0,0,0,0");
    CHECK(tree.elements[shelfBar].properties["Margin"].text != "0,16,3,88");
}

// A page Cupertino does not know, or a known one whose list is not where it was seen, stops above the capsule as before
// rather than lose its end under it: an Apple update that adds or reshapes a page shows a band, not a hidden last row.
TEST_CASE(Session_CupertinoKeepsTheEndOfAPageItDoesNotKnow) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cupertino";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.playbar = "bottom";
    auto theme = std::make_shared<const th::Theme>(th::LoadTheme("cupertino", folder.generic_string(), files, options));

    FakeTree tree;
    const th::Value none{th::ValueKind::Thickness, "0,0,0,0"};
    auto add = [&](int parent, const char* type, const char* name) {
        return static_cast<int>(tree.Add(parent, type, name, {{"Margin", none}})) - 1;
    };
    auto page = [&](const char* name) {
        return add(add(add(add(-1, "Grid", "MainContent"), "ContentControl", ""), "ContentPresenter", ""), "Grid", name);
    };
    const int future = page("FuturePageContent");
    add(future, "ListView", "");
    const int stacked = page("StackedPageContent");
    add(stacked, "ListView", "");
    const int bare = page("StackedPageContent");  // its list not built the way it was seen
    add(bare, "ItemsRepeater", "");
    // Artists: a header bar, then the detail column, empty while an artist loads, or of a kind never seen.
    auto artists = [&](const char* detail) {
        const int side = page("SideBySidePageContent");
        add(add(add(side, "ContentControl", "PageHeaderBar"), "ContentPresenter", ""), "Grid", "PageHeaderBar");
        const int column = add(add(side, "ContentControl", ""), "ContentPresenter", "");
        if (detail) add(column, "Grid", detail);
        return side;
    };
    const int seen = artists("FixedDetailListSectionContent");
    const int loading = artists(nullptr);
    const int other = artists("FixedGroupedGridSectionContent");

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.themeId = "cupertino";
    request.theme = theme;
    request.generation = 1;
    session.Tick(tree, request);

    CHECK(tree.elements[future].properties["Margin"].text == "0,0,0,88");
    CHECK(tree.elements[stacked].properties["Margin"].text == "0,0,0,0");
    CHECK(tree.elements[bare].properties["Margin"].text == "0,0,0,88");
    CHECK(tree.elements[seen].properties["Margin"].text == "0,0,0,0");
    CHECK(tree.elements[loading].properties["Margin"].text == "0,0,0,0");
    CHECK(tree.elements[other].properties["Margin"].text == "0,0,0,88");
}

// Cupertino's song spans the capsule and Ampify gives it its margin: the theme gives bottom-bar's back, so its passes
// never take the song's margin from Ampify's code. A pass that did put it back for a frame, every few seconds, until
// Ampify fitted it again.
TEST_CASE(Session_CupertinoLeavesTheSongsMarginToAmpify) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cupertino";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.playbar = "bottom";
    auto theme = std::make_shared<const th::Theme>(th::LoadTheme("cupertino", folder.generic_string(), files, options));

    FakeTree tree;
    tree.size = th::ViewSize{1400, 800};  // bottom-bar's narrower songs (@media) take part too
    const th::Value none{th::ValueKind::Thickness, "0,0,0,0"};
    auto cell = [&](const char* column) {
        return std::map<std::string, th::Value>{{"Margin", none},
                                                {"Grid.Column", {th::ValueKind::Number, column}},
                                                {"Grid.ColumnSpan", {th::ValueKind::Number, "1"}},
                                                {"Width", {th::ValueKind::Length, "NaN"}},
                                                {"MaxWidth", {th::ValueKind::Length, "inf"}},
                                                {"HorizontalAlignment", {th::ValueKind::Keyword, "Center"}}};
    };
    tree.Add(-1, "Grid", "TransportBar", {{"Margin", none}});
    tree.Add(0, "Grid", "", cell("0"));
    const int song = static_cast<int>(tree.Add(0, "Grid", "", cell("1"))) - 1;
    tree.Add(0, "Grid", "", cell("2"));

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.themeId = "cupertino";
    request.theme = theme;
    request.generation = 1;
    session.Tick(tree, request);
    CHECK(tree.elements[song].properties["Grid.ColumnSpan"].text == "4");
    CHECK(tree.elements[song].properties["Width"].text == "NaN");
    CHECK(tree.elements[song].properties["MaxWidth"].text == "520");
    CHECK(tree.elements[song].properties["Margin"].text == "0,0,0,0");

    tree.elements[song].properties["Margin"] = th::Value{th::ValueKind::Thickness, "237,0,77,0"};  // Ampify's fit
    session.Tick(tree, request);
    session.Reapply(tree);
    CHECK(tree.elements[song].properties["Margin"].text == "237,0,77,0");
}

TEST_CASE(Session_RestoresOnANewGenerationAndStylesNewElements) {
    MemoryFiles files;
    files.files["user.css"] = kPageRules;
    auto first = std::make_shared<const th::Theme>(Load(files));

    MemoryFiles other;
    other.files["user.css"] = "Page { background: #FF303030; }\n";
    auto second = std::make_shared<const th::Theme>(Load(other));

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);

    th::SessionRequest request;
    request.themeId = "first";
    request.theme = first;
    request.generation = 1;
    session.Tick(tree, request);
    CHECK(session.Active());
    CHECK(tree.elements[0].properties["Background"].text == "#FF101010");

    // A page opened after the first tick gets the rules on the next tick, without a new generation.
    tree.Add(0, "TextBlock", "", {{"Foreground", Brush("#FF111111")}});
    session.Tick(tree, request);
    CHECK(tree.elements[5].properties["Foreground"].text == "#FFEEEEEE");

    request.themeId = "second";
    request.theme = second;
    request.generation = 2;
    session.Tick(tree, request);
    CHECK(tree.elements[0].properties["Background"].text == "#FF303030");
    CHECK(tree.elements[1].properties["Background"].text == "#FF0000FF");  // the first theme's change is undone

    th::SessionRequest none;
    none.generation = 3;
    session.Tick(tree, none);
    CHECK(!session.Active());
    CHECK(tree.elements[0].properties["Background"].text == "#FF000000");
}

TEST_CASE(Session_AThemeEditedLiveGoesOverItself) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0A84FF\n";
    files.files["user.css"] = "Page { background: #FF101010; }\nGrid#Bar { background: #FF202020; }\n";
    auto first = std::make_shared<const th::Theme>(Load(files));
    MemoryFiles edited;
    edited.files["user.css"] = "Page { background: #FF303030; }\n";  // the Bar rule and the accent are gone
    auto second = std::make_shared<const th::Theme>(Load(edited));

    FakeTree tree = MakePage();
    tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF000000");
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);

    th::SessionRequest request;
    request.themeId = "live";
    request.theme = first;
    request.generation = 1;
    session.Tick(tree, request);
    CHECK(tree.elements[1].properties["Background"].text == "#FF202020");
    CHECK(tree.resources["AccentFillColorDefaultBrush"].text == "#FF0A84FF");

    // Saved again: the new version goes over the old one, with no restore of everything in between.
    request.theme = second;
    request.generation = 2;
    session.Tick(tree, request);
    CHECK(log.str().find("Theme removed") == std::string::npos);
    CHECK(tree.elements[0].properties["Background"].text == "#FF303030");
    CHECK(tree.elements[1].properties["Background"].text == "#FF0000FF");  // given back
    CHECK(tree.resources["AccentFillColorDefaultBrush"].text == "#FF000000");
    // The pass after the save is reported: the new background, the Bar and the accent given back.
    CHECK(log.str().find(": 3 value(s) applied") != std::string::npos);

    // Another theme still starts from Apple Music's own values.
    request.themeId = "other";
    request.theme = first;
    request.generation = 3;
    session.Tick(tree, request);
    CHECK(log.str().find("Theme removed") != std::string::npos);
    CHECK(tree.elements[0].properties["Background"].text == "#FF101010");
}

TEST_CASE(Session_ANewSongsColoursApplyWithoutWritingTheSourcesAgain) {
    MemoryFiles files;
    files.files["user.css"] = "Page { background: #FF101010; }\n";
    auto first = std::make_shared<const th::Theme>(Load(files));
    files.files["user.css"] = "Page { background: #FF303030; }\n";  // as var(--art-1) gives it for the next song
    auto second = std::make_shared<const th::Theme>(Load(files));

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.themeId = "art";
    request.theme = first;
    request.generation = 1;
    session.Tick(tree, request);
    const std::string before = log.str();

    request.theme = second;
    request.generation = 2;
    request.artworkOnly = true;
    session.Tick(tree, request);

    CHECK(tree.elements[0].properties["Background"].text == "#FF303030");
    CHECK(log.str().substr(before.size()).find(" loaded") == std::string::npos);
    CHECK(log.str().find("Theme removed") == std::string::npos);

    // A generation missed in between (the window hidden) may hold a real change: that one is written as usual.
    const std::string afterQuiet = log.str();
    request.theme = first;
    request.generation = 4;
    session.Tick(tree, request);
    CHECK(log.str().substr(afterQuiet.size()).find(" loaded") != std::string::npos);
}

TEST_CASE(Session_ReturnsAnInspectorDumpOnlyWhenAsked) {
    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);

    th::SessionRequest request;
    CHECK(!session.Tick(tree, request).has_value());

    request.inspect = true;
    std::optional<th::Inspection> dump = session.Tick(tree, request);
    CHECK(dump.has_value());
    if (dump) CHECK(th::InspectionText(*dump).find("Tree (5 elements)") != std::string::npos);

    FakeTree empty;
    CHECK(!session.Tick(empty, request).has_value());  // no content yet: asked again on the next tick
}

TEST_CASE(Session_RefusesAThemeThatIsNotUsable) {
    MemoryFiles files;
    files.files["resources.xaml"] = "<ResourceDictionary><X x:Key=\"Secret\"/></ResourceDictionary>";
    std::set<std::string> none;
    auto refused = std::make_shared<const th::Theme>(Load(files, {"", &none, {}}));
    CHECK(!refused->usable);

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);

    th::SessionRequest request;
    request.themeId = "broken";
    request.theme = refused;
    request.generation = 1;
    session.Tick(tree, request);
    CHECK(!session.Active());
    CHECK(log.str().find("\"broken\" refused") != std::string::npos);
}

TEST_CASE(Parts_ColoursResourcesAndAssetsCanBeSwitchedOff) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Base]\nAccentFillColorDefaultBrush = 0A84FF\n";
    files.files["resources.xaml"] = "<ResourceDictionary><X x:Key=\"AccentFillColorDefaultBrush\"/></ResourceDictionary>";
    files.files["images/bg.png"] = "PNG";
    files.files["user.css"] = "Page { background: url(images/bg.png); }\nTextBlock { font-size: 15px; }\n";
    std::set<std::string> allowed{"AccentFillColorDefaultBrush"};

    th::LoadOptions all{"", &allowed, {}};
    th::Theme full = Load(files, all);
    CHECK(full.usable);
    CHECK(full.resources.size() == 1);
    CHECK(!full.resourceDictionary.empty());
    // With the album's artist in the accent, in its two forms (ArtistInLinkColour), the progress line in the accent
    // (ScrubberInAccent), the now-playing bars (NowPlayingBarsInAccent), the shuffle icon while on (ShuffleInAccent),
    // Up Next's Clear and autoplay (UpNextInAccent), repeat while on (RepeatInAccent), the queue button's autoplay
    // round (AutoplayBadgeInAccent).
    CHECK(OwnRules(full) == 11);

    th::LoadOptions none{"", &allowed, {false, false, false}};
    th::Theme off = Load(files, none);
    CHECK(off.usable);
    CHECK(off.resources.empty());                 // colours off: no brush is replaced
    CHECK(off.resourceDictionary.empty());        // resources off: no dictionary
    CHECK(off.assignments.empty());               // resources off: no rule, which includes the images
    CHECK(off.palette.Find("AccentFillColorDefaultBrush").has_value());  // the palette stays for $names

    th::LoadOptions noAssets{"", &allowed, {true, true, false}};
    th::Theme withoutImages = Load(files, noAssets);
    CHECK(OwnRules(withoutImages) == 10);  // the font and accent rules stay, not the image's
    CHECK(!ProblemContaining(withoutImages, "assets").empty());
}

TEST_CASE(Parts_AssetsOffAlsoTurnOffApplesImmersionBackground) {
    MemoryFiles files;
    files.files["user.css"] = "Grid::before { content: immersion; }\n";
    std::set<std::string> allowed;

    th::Theme withImages = Load(files, th::LoadOptions{"", &allowed, {true, true, true}});
    th::Theme withoutImages = Load(files, th::LoadOptions{"", &allowed, {true, true, false}});

    auto immersion = [](const th::Theme& theme) {
        return std::any_of(theme.assignments.begin(), theme.assignments.end(), [](const th::Assignment& assignment) {
            return assignment.property == "Content" && assignment.value.text == th::kImmersionContent;
        });
    };
    CHECK(immersion(withImages));
    CHECK(!immersion(withoutImages));
    CHECK(!ProblemContaining(withoutImages, "assets").empty());
}

TEST_CASE(Parts_ReadBackFromSettings) {
    ampify::Settings settings;
    th::ThemeSettings value;
    value.parts = {false, true, false};
    th::WriteThemeSettings(settings, value);
    th::ThemeSettings back = th::ReadThemeSettings(settings);
    CHECK(!back.parts.colors);
    CHECK(back.parts.resources);
    CHECK(!back.parts.assets);
    CHECK(th::ReadThemeSettings(ampify::Settings{}).parts.colors);  // defaults are on
}

namespace {

std::vector<std::string> Args(std::initializer_list<const char*> values) {
    return std::vector<std::string>(values.begin(), values.end());
}

}  // namespace

TEST_CASE(Commands_NamesReportsClassesFoundInNoTree) {
    ampify::test::ScratchDir rootDir("names");
    std::string root = rootDir.string();
    std::filesystem::path folder(root);
    { std::ofstream(folder / "tiny.json") << R"({"version":1,"nodes":[{"index":0,"type":"Grid","name":"Nothing","parent":-1,"depth":0}]})"; }
    { std::ofstream(folder / "broken.json") << "[]"; }

    std::ostringstream out;
    std::ostringstream err;
    // A tree with one unknown element: no stable name matches it, so the check fails and lists them.
    CHECK(th::RunNames({folder / "tiny.json"}, out, err) == 1);
    CHECK(out.str().find("Stable names checked against 1 tree(s):") != std::string::npos);
    CHECK(out.str().find("Found in no tree (") != std::string::npos);

    std::ostringstream badOut;
    std::ostringstream badErr;
    CHECK(th::RunNames({folder / "broken.json"}, badOut, badErr) == 2);
    CHECK(badErr.str().find("broken.json") != std::string::npos);
    CHECK(th::RunNames({folder / "absent.json"}, badOut, badErr) == 2);
    std::filesystem::remove_all(folder);
}

TEST_CASE(Commands_WatchRechecksWhenAFileChanges) {
    ampify::test::ScratchDir rootDir("watch");
    std::string root = rootDir.string();
    std::filesystem::path folder(root);
    { std::ofstream(folder / "colors.ini") << "[Base]\nAccent = 0A84FF\n"; }

    std::ostringstream out;
    std::ostringstream err;
    int pauses = 0;
    auto pause = [&] {
        pauses++;
        if (pauses == 1) { std::ofstream(folder / "user.css") << "Page { background: #FFF; }\n"; }
    };

    int status = th::RunWatch(Args({"watch", root.c_str(), "--polls", "3"}), out, err, pause);
    CHECK(status == 0);
    CHECK(pauses == 3);
    CHECK(out.str().find("Change detected in " + folder.filename().string()) != std::string::npos);

    // One check at the start, one after the change: two reports, the second one with the new rule.
    std::string text = out.str();
    size_t first = text.find("--- checked");
    CHECK(first != std::string::npos);
    CHECK(first != std::string::npos && text.find("--- checked", first + 1) != std::string::npos);
    CHECK(text.find("Page → Background = #FFFFFFFF") != std::string::npos);
    std::filesystem::remove_all(folder);
}

TEST_CASE(Commands_WatchRejectsBadUse) {
    std::ostringstream out;
    std::ostringstream err;
    auto nothing = [] {};
    CHECK(th::RunWatch(Args({"watch"}), out, err, nothing) == 2);
    CHECK(th::RunWatch(Args({"watch", "/no/such/folder/for/ampify"}), out, err, nothing) == 2);
    CHECK(th::RunWatch(Args({"watch", "x", "--polls", "many"}), out, err, nothing) == 2);
}

namespace {

// A NavigationView with items that can be reordered, as the real sidebar can (NavigationView.MenuItems.Move).
// Snapshot lists the items in their current order; Order reads and moves the position of an item.
class ListTree final : public th::TreeBackend {
public:
    struct Item {
        th::NodeId id = 0;
        std::string name;
        th::Value visibility{th::ValueKind::Visibility, "Visible"};
    };
    std::vector<Item> items;  // current order
    int moves = 0;            // positions written

    explicit ListTree(std::vector<std::string> names) {
        for (const std::string& name : names) items.push_back({items.size() + 2, name, {}});
        for (Item& item : items) item.visibility = {th::ValueKind::Visibility, "Visible"};
    }

    std::vector<std::string> Names() const {
        std::vector<std::string> names;
        for (const Item& item : items) names.push_back(item.name);
        return names;
    }

    std::vector<th::NodeInfo> Snapshot() override {
        std::vector<th::NodeInfo> nodes;
        nodes.push_back({1, "NavigationView", "", "Sidebar", -1, 0});
        for (const Item& item : items) nodes.push_back({item.id, "NavigationViewItem", "", item.name, 0, 1});
        return nodes;
    }

    std::optional<th::Value> Read(th::NodeId id, std::string_view property) override {
        int index = IndexOf(id);
        if (index < 0) return std::nullopt;
        if (property == th::kOrderProperty) return th::Value{th::ValueKind::Number, std::to_string(index)};
        if (property == "Visibility") return items[index].visibility;
        return std::nullopt;
    }

    bool Write(th::NodeId id, std::string_view property, const th::Value& value) override {
        int index = IndexOf(id);
        if (index < 0) return false;
        if (property == "Visibility") {
            items[index].visibility = value;
            return true;
        }
        if (property != th::kOrderProperty) return false;
        int target = std::stoi(value.text);
        if (target < 0 || target >= static_cast<int>(items.size())) return false;
        moves++;
        Item moved = items[index];
        items.erase(items.begin() + index);
        items.insert(items.begin() + target, moved);
        return true;
    }

    std::vector<std::string> ResourceKeys() override { return {}; }
    std::optional<th::Value> ReadResource(std::string_view) override { return std::nullopt; }
    bool WriteResource(std::string_view, const th::Value&) override { return false; }
    bool SetDictionary(std::string_view) override { return true; }

private:
    int IndexOf(th::NodeId id) const {
        for (size_t i = 0; i < items.size(); i++) {
            if (items[i].id == id) return static_cast<int>(i);
        }
        return -1;
    }
};

std::shared_ptr<const th::Theme> Shared(th::Theme theme) {
    return std::make_shared<const th::Theme>(std::move(theme));
}

th::Theme LoadSnippetFrom(MemoryFiles& files, const char* id, const th::Theme* base, th::LoadOptions options = {}) {
    return th::LoadSnippet(id, std::string("C:/snippets/") + id, files, base, options);
}

// Cupertino lifts nothing on the progress line itself, so a snippet's image on it (the Progress line snippet's mascot)
// still gets the room Ampify works out: the line's slot grows to 18 and moves down by what it gained over the 3-pixel
// track's 7.
TEST_CASE(Snippets_CupertinosLineLeavesAMascotItsRoom) {
    std::filesystem::path folder = std::filesystem::path(AMPIFY_SOURCE_DIR) / "themes" / "cupertino";
    th::FolderFiles files(folder);
    th::LoadOptions options;
    options.playbar = "bottom";
    auto theme = Shared(th::LoadTheme("cupertino", folder.generic_string(), files, options));
    MemoryFiles mascot;
    mascot.files["cat.gif"] = "GIF89a";
    mascot.files["user.css"] = ".scrubber Grid#HorizontalTemplate::after { content: url(\"cat.gif\"); }\n";
    std::vector<std::shared_ptr<const th::Theme>> snippets{Shared(LoadSnippetFrom(mascot, "a", theme.get()))};
    th::Theme composed = th::ComposeTheme(theme.get(), snippets, nullptr);
    auto shown = [&](std::string_view property) {
        const th::Assignment* best = nullptr;
        for (const th::Assignment& assignment : composed.assignments) {
            if (assignment.selector.text != ".scrubber" || assignment.property != property) continue;
            if (!best || assignment.layer >= best->layer) best = &assignment;
        }
        return best ? best->value.text : std::string("ABSENT");
    };
    CHECK(shown("Height") == "18");
    CHECK(shown("RenderTransform") == "1,1,0,0,11");
}

void WriteFile(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

}  // namespace

TEST_CASE(Properties_FlowDirectionAndOrder) {
    th::Palette palette;
    MemoryFiles files;
    CHECK(Converted("flow-direction", "rtl", palette, files) == "RightToLeft");
    CHECK(Converted("flow-direction", "Right-To-Left", palette, files) == "RightToLeft");
    CHECK(Converted("direction", "ltr", palette, files) == "LeftToRight");
    CHECK(Converted("flow-direction", "up", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(th::FindProperty("flow-direction")->xaml == "FlowDirection");

    // color-scheme: an element and its children in light or dark mode, whatever the window's mode.
    CHECK(Converted("color-scheme", "dark", palette, files) == "Dark");
    CHECK(Converted("color-scheme", " Light ", palette, files) == "Light");
    CHECK(Converted("color-scheme", "normal", palette, files) == "Default");
    CHECK(Converted("color-scheme", "sepia", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(th::FindProperty("color-scheme")->xaml == "RequestedTheme");

    CHECK(Converted("order", "2", palette, files) == "2");
    CHECK(Converted("order", "007", palette, files) == "7");
    CHECK(Converted("order", "-1", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("order", "1.5", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(th::FindProperty("order")->xaml == th::kOrderProperty);
}

TEST_CASE(Properties_MoveToNamesAContainer) {
    th::Palette palette;
    MemoryFiles files;
    CHECK(Converted("move-to", "\"Grid#TransportBar > Grid:nth-child(1)\"", palette, files) ==
          "Grid#TransportBar > Grid:nth-child(1)");
    CHECK(Converted("move-to", "Grid#Controls", palette, files) == "Grid#Controls");
    CHECK(Converted("move-to", "\"\"", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(th::FindProperty("move-to")->xaml == th::kMoveToProperty);
}

TEST_CASE(Engine_MovesItemsInOrderAndUndoesTheMoves) {
    ListTree tree({"A", "B", "C", "D"});
    MemoryFiles files;
    // D first, then B: listed items come first in the listed order, the others keep theirs after them.
    files.files["user.css"] = "#D { order: 0; }\n#B { order: 1; }\n";
    th::Theme theme = Load(files);

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK((tree.Names() == std::vector<std::string>{"D", "B", "A", "C"}));
    CHECK(first.applied == 2);

    th::ThemeEngine::Report second = engine.Apply(theme, tree);  // the next tick writes nothing
    CHECK(second.applied == 0);
    CHECK((tree.Names() == std::vector<std::string>{"D", "B", "A", "C"}));

    engine.Restore(tree);
    CHECK((tree.Names() == std::vector<std::string>{"A", "B", "C", "D"}));
}

// A later `order: revert` over an earlier `order` puts the item back where Apple Music has it, even when the same theme
// is saved again (OrderRules).
TEST_CASE(Session_RevertOfAnOrderGivesTheItemItsPlaceBack) {
    ListTree tree({"A", "B", "C", "D"});
    MemoryFiles moved;
    moved.files["user.css"] = "#D { order: 0; }\n";
    MemoryFiles reverted;
    reverted.files["user.css"] = "#D { order: 0; }\n#D { order: revert; }\n";

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.themeId = "t";
    request.theme = std::make_shared<const th::Theme>(Load(moved));
    request.generation = 1;
    session.Tick(tree, request);
    CHECK((tree.Names() == std::vector<std::string>{"D", "A", "B", "C"}));

    request.theme = std::make_shared<const th::Theme>(Load(reverted));
    request.generation = 2;
    session.Tick(tree, request);
    CHECK((tree.Names() == std::vector<std::string>{"A", "B", "C", "D"}));
}

// Another theme over the same sidebar.json moves nothing: a sidebar group moved away and back came out empty. The place
// Apple Music gave each item is still known, for when the order goes.
TEST_CASE(Session_AnotherThemeWithTheSameOrderMovesNothing) {
    ListTree tree({"A", "B", "C", "D"});
    MemoryFiles plain;
    plain.files["user.css"] = "#A { visibility: hidden; }\n";
    MemoryFiles order;
    order.files["user.css"] = "#D { order: 0; }\n#B { order: 1; }\n";

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.themeId = "one";
    request.theme = std::make_shared<const th::Theme>(Load(plain));
    request.layout = std::make_shared<const th::Theme>(Load(order));
    request.generation = 1;
    session.Tick(tree, request);
    CHECK((tree.Names() == std::vector<std::string>{"D", "B", "A", "C"}));
    const int moves = tree.moves;

    MemoryFiles other;
    other.files["user.css"] = "#C { visibility: hidden; }\n";
    request.themeId = "two";
    request.theme = std::make_shared<const th::Theme>(Load(other));
    request.generation = 2;
    session.Tick(tree, request);
    CHECK(tree.moves == moves);
    CHECK((tree.Names() == std::vector<std::string>{"D", "B", "A", "C"}));
    CHECK(tree.items[2].visibility.text == "Visible");  // the first theme's own value did go

    request.layout = nullptr;
    request.generation = 3;
    session.Tick(tree, request);
    CHECK((tree.Names() == std::vector<std::string>{"A", "B", "C", "D"}));
}

TEST_CASE(Engine_MovesAnElementIntoAnotherContainerAndUndoesIt) {
    FakeTree tree;
    tree.Add(-1, "Grid", "TransportBar");                                  // id 1
    tree.Add(0, "Grid", "Controls");                                       // id 2
    tree.Add(0, "Grid", "LCD");                                            // id 3
    th::NodeId scrubber = tree.Add(2, "ScrubberControl", "LCDScrubber");  // id 4, in LCD
    MemoryFiles files;
    files.files["user.css"] = "ScrubberControl#LCDScrubber { move-to: \"Grid#Controls\"; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK(first.applied == 1);
    CHECK(tree.elements[scrubber - 1].info.parent == 1);  // now in Controls, id 2

    th::ThemeEngine::Report second = engine.Apply(theme, tree);  // the next tick moves nothing
    CHECK(second.applied == 0);
    CHECK(tree.elements[scrubber - 1].info.parent == 1);

    // Apple rebuilds the scrubber in its own panel: the next pass moves the new one too.
    tree.Remove(scrubber);
    th::NodeId rebuilt = tree.Add(2, "ScrubberControl", "LCDScrubber");
    engine.Apply(theme, tree);
    CHECK(tree.elements[rebuilt - 1].info.parent == 1);

    engine.Restore(tree);
    CHECK(tree.elements[rebuilt - 1].info.parent == 2);  // back in LCD
    CHECK(engine.OriginalCount() == 0);
}

namespace {

// TransportBar > Controls, and LCD > Time, LCDScrubber: the scrubber is the second child of LCD.
FakeTree MakeTransportBar() {
    FakeTree tree;
    tree.Add(-1, "Grid", "TransportBar");                // id 1
    tree.Add(0, "Grid", "Controls");                     // id 2
    tree.Add(0, "Grid", "LCD");                          // id 3
    tree.Add(2, "TextBlock", "Time");                    // id 4
    tree.Add(2, "ScrubberControl", "LCDScrubber");       // id 5
    return tree;
}

}  // namespace

TEST_CASE(Engine_GivesBackAMovedElementWhenItsRuleGoesWithoutARestore) {
    FakeTree tree = MakeTransportBar();
    MemoryFiles moved;
    moved.files["user.css"] = "ScrubberControl#LCDScrubber { move-to: \"Grid#Controls\"; }\n";
    MemoryFiles notMoved;
    notMoved.files["user.css"] = "TextBlock#Time { opacity: 0.5; }\n";
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(Load(moved), tree);
    CHECK(tree.elements[4].info.parent == 1);  // in Controls

    // Another value of a setting of the same theme: the session goes over it without a Restore.
    engine.Rearm();
    engine.Apply(Load(notMoved), tree);

    CHECK(tree.elements[4].info.parent == 2);  // back in LCD
    CHECK(!tree.reparented.empty() && tree.reparented.back() == std::make_tuple(th::NodeId{5}, th::NodeId{3}, 1));
    CHECK(log.str().find("Moved back: ScrubberControl#LCDScrubber") != std::string::npos);
    engine.Restore(tree);
    CHECK(tree.elements[4].info.parent == 2);  // nothing left to undo
}

// `revert` gives a property back to Apple Music: a later rule with it undoes an earlier one, as a theme undoes a rule
// of a layout it imports, and the element keeps its own value. The other properties of the earlier rule stay.
TEST_CASE(Engine_RevertKeepsAppleMusicsOwnValue) {
    FakeTree tree = MakeTransportBar();
    tree.elements[2].properties["Margin"] = th::Value{th::ValueKind::Thickness, "1,2,3,4"};  // Grid#LCD
    tree.elements[2].properties["Opacity"] = th::Value{th::ValueKind::Number, "1"};
    MemoryFiles files;
    files.files["user.css"] = "Grid#LCD { margin: 4 0 4 8; opacity: 0.5; }\nGrid#LCD { margin: REVERT; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);

    CHECK(tree.elements[2].properties["Margin"].text == "1,2,3,4");
    CHECK(tree.elements[2].properties["Opacity"].text == "0.5");
    CHECK(std::count(tree.written.begin(), tree.written.end(), "Margin") == 0);

    // Something else changes it meanwhile (Ampify's own code): the next pass leaves it.
    tree.elements[2].properties["Margin"] = th::Value{th::ValueKind::Thickness, "9,2,9,4"};
    engine.Apply(theme, tree);
    CHECK(tree.elements[2].properties["Margin"].text == "9,2,9,4");
}

// A value the theme wrote comes back to Apple's when a `revert` wins it later, without a Restore between (another value
// of a setting, or a snippet turned on).
TEST_CASE(Engine_RevertGivesBackAValueTheThemeWrote) {
    FakeTree tree = MakeTransportBar();
    tree.elements[2].properties["Margin"] = th::Value{th::ValueKind::Thickness, "1,2,3,4"};
    MemoryFiles set;
    set.files["user.css"] = "Grid#LCD { margin: 4 0 4 8; }\n";
    MemoryFiles reverted;
    reverted.files["user.css"] = "Grid#LCD { margin: 4 0 4 8; }\nGrid#TransportBar > Grid#LCD { margin: revert; }\n";
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(Load(set), tree);
    CHECK(tree.elements[2].properties["Margin"].text == "8,4,0,4");

    engine.Rearm();
    engine.Apply(Load(reverted), tree);
    CHECK(tree.elements[2].properties["Margin"].text == "1,2,3,4");
    CHECK(engine.OriginalCount() == 0);
}

// `revert` ranks as any value does: a rule marked !important holds against it, and `revert !important` beats that rule.
TEST_CASE(Engine_RevertRanksLikeAnyValue) {
    FakeTree tree = MakeTransportBar();
    tree.elements[2].properties["Margin"] = th::Value{th::ValueKind::Thickness, "1,2,3,4"};
    MemoryFiles held;
    held.files["user.css"] = "Grid#LCD { margin: 4 0 4 8 !important; }\nGrid#TransportBar > Grid#LCD { margin: revert; }\n";
    MemoryFiles given;
    given.files["user.css"] = "Grid#LCD { margin: 4 0 4 8 !important; }\nGrid#LCD { margin: revert !important; }\n";
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(Load(held), tree);
    CHECK(tree.elements[2].properties["Margin"].text == "8,4,0,4");

    engine.Rearm();
    engine.Apply(Load(given), tree);
    CHECK(tree.elements[2].properties["Margin"].text == "1,2,3,4");
}

// On a panel, a reverted colour reaches the texts inside as Apple's own, over the colour a panel above passes down.
TEST_CASE(Engine_RevertOnAPanelReachesItsTexts) {
    MemoryFiles files;
    files.files["user.css"] = "Grid#Header { color: #FFFF0000; }\nStackPanel#Row { color: revert; }\n";
    FakeTree tree;
    th::NodeId header = tree.Add(-1, "Grid", "Header");
    th::NodeId row = tree.Add(0, "StackPanel", "Row");
    tree.elements[header - 1].info.panel = true;
    tree.elements[row - 1].info.panel = true;
    th::NodeId outside = tree.Add(0, "TextBlock", "Outside", {{"Foreground", Brush("#FF123456")}});
    th::NodeId inside = tree.Add(1, "TextBlock", "Inside", {{"Foreground", Brush("#FF123456")}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(Load(files), tree);

    CHECK(tree.Shown(outside, "Foreground").text == "#FFFF0000");
    CHECK(tree.Shown(inside, "Foreground").text == "#FF123456");
    CHECK(log.str().find("has no property") == std::string::npos);
}

// Under a state or on ::before and ::after, a value comes and goes over the element's own: no Apple's value to give back.
TEST_CASE(Theme_RevertOnlyInARuleWithoutAStateOrAnImage) {
    MemoryFiles files;
    files.files["user.css"] = ".play-button { background: revert !important; }\n"
                              ".play-button:hover { background: revert; }\n"
                              ".lcd::before { margin: revert; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.size() == 2);
    const th::Assignment* plain = AssignmentFor(theme, ".play-button", "Background");
    CHECK(plain && plain->revert && plain->important);
    CHECK(std::count_if(theme.assignments.begin(), theme.assignments.end(),
                        [](const th::Assignment& assignment) { return assignment.revert; }) == 1);
}

TEST_CASE(Engine_GivesBackAMovedElementWhenItsMediaStopsMatching) {
    FakeTree tree = MakeTransportBar();
    tree.size = th::ViewSize{800, 600};
    MemoryFiles files;
    files.files["user.css"] =
        "@media (max-width: 1000px) { ScrubberControl#LCDScrubber { move-to: \"Grid#Controls\"; } }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);
    CHECK(tree.elements[4].info.parent == 1);

    tree.size = th::ViewSize{1200, 600};
    engine.Apply(theme, tree);

    CHECK(tree.elements[4].info.parent == 2);
    CHECK(!tree.reparented.empty() && tree.reparented.back() == std::make_tuple(th::NodeId{5}, th::NodeId{3}, 1));
    CHECK(engine.OriginalCount() == 0);

    tree.size = th::ViewSize{800, 600};  // narrow again: it moves again
    engine.Apply(theme, tree);
    CHECK(tree.elements[4].info.parent == 1);
}

TEST_CASE(Engine_RefusesAMoveWhoseTargetIsMissing) {
    FakeTree tree;
    tree.Add(-1, "Grid", "LCD");
    th::NodeId scrubber = tree.Add(0, "ScrubberControl", "LCDScrubber");
    MemoryFiles files;
    files.files["user.css"] = "ScrubberControl#LCDScrubber { move-to: \"Grid#Nowhere\"; }\n";
    th::Theme theme = Load(files);

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(report.refused == 1);
    CHECK(report.applied == 0);
    CHECK(tree.elements[scrubber - 1].info.parent == 0);  // still in LCD
    CHECK(log.str().find("no element matches") != std::string::npos);
}

TEST_CASE(Builtins_CentreBarMovesTheProgressLineOverTheCells) {
    MemoryFiles files;
    files.files["user.css"] = "@import \"ampify:bottom-bar\";\n@import \"ampify:centre-bar\";\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    std::vector<std::string> moved;  // the selectors of the elements the module moves
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.property != th::kMoveToProperty) continue;
        if (assignment.value.text.starts_with("Grid#TickerTapeGrid")) continue;  // the badge and the star, bottom-bar's
        moved.push_back(assignment.selector.text);
        // The line lies over the three cells: under the song and the toggles, its ends took no click.
        const bool line = assignment.selector.text == ".scrubber";
        CHECK(assignment.value.text == (line ? "Grid#TransportBar" : "Grid#TransportBar > Grid:nth-child(1)"));
    }
    // The progress line, the loading line under both its names (in the song, then where it was moved), and the times.
    CHECK(moved.size() == 5);
}

namespace {

// "left,top,right,bottom" as numbers.
std::vector<double> Sides(const std::string& thickness) {
    std::vector<double> sides;
    std::stringstream stream(thickness);
    for (std::string side; std::getline(stream, side, ',');) sides.push_back(std::atof(side.c_str()));
    if (sides.size() != 4) sides.assign(4, -1);
    return sides;
}

th::Theme CentreBar(const std::string& extra = {}, const th::LoadOptions& options = {}) {
    MemoryFiles files;
    files.files["user.css"] = extra + "@import \"ampify:bottom-bar\";\n@import \"ampify:centre-bar\";\n";
    return Load(files, options);
}

constexpr double kBarWidths[] = {1800, 1500, 1200, 1000, 900};

}  // namespace

// The line's template repeats its margin inside: a bottom margin alone left the 6-pixel line no height at all. Twice 5
// under, taken back above, lift it the 10 the buttons' cell keeps under the times, at its full height.
TEST_CASE(Builtins_CentreBarLiftsTheLineAtItsFullHeight) {
    th::Theme theme = CentreBar();
    for (double width : kBarWidths) {
        std::vector<double> line = Sides(ValueAtWidth(theme, ".scrubber", "Margin", width));
        CHECK(line[1] == -5);
        CHECK(line[3] == 5);
    }
}

// On screen the line's inset is twice its margin (the template repeats it): the elapsed time stands just outside its
// left end, and the line stays centred under the buttons.
TEST_CASE(Builtins_CentreBarPutsTheElapsedTimeAtTheLinesStart) {
    th::Theme theme = CentreBar();
    for (double width : kBarWidths) {
        std::vector<double> line = Sides(ValueAtWidth(theme, ".scrubber", "Margin", width));
        std::vector<double> elapsed = Sides(ValueAtWidth(theme, ".current-time", "Margin", width));
        CHECK(line[0] == line[2]);
        CHECK(line[0] * 2 == elapsed[0] + 40);
    }
}

// Apple Music shows the thumb while the pointer is over the song's display, which the line has left.
TEST_CASE(Builtins_CentreBarShowsTheThumbOverTheLine) {
    th::Theme theme = CentreBar();
    CHECK(ValueAtWidth(theme, ".scrubber:hover Thumb#HorizontalThumb", "Visibility", 1500) == "Visible");
}

// The 3-pixel track is at the top of the 6-pixel line: 6 under the cell's foot puts the digits' middle on it (measured).
TEST_CASE(Builtins_CentreBarCentresTheElapsedTimeOnTheTrack) {
    th::Theme theme = CentreBar();
    for (double width : kBarWidths) {
        CHECK(Sides(ValueAtWidth(theme, ".current-time", "Margin", width))[3] == -6);
    }
}

TEST_CASE(Builtins_CentreBarKeepsTheLineAndTimesClearOfTheSong) {
    th::Theme theme = CentreBar();
    for (double width : kBarWidths) {
        const double song = std::atof(ValueAtWidth(theme, ".now-playing", "Width", width).c_str());
        CHECK(song > 0);
        CHECK(Sides(ValueAtWidth(theme, ".current-time", "Margin", width))[0] >= song + 8);
    }
}

TEST_CASE(Builtins_CentreBarFollowsTheSongWidthOfTheTheme) {
    th::Theme theme = CentreBar(":root { --song-width-folded: 330; }\n");
    CHECK(Sides(ValueAtWidth(theme, ".current-time", "Margin", 1200))[0] == 330 + 8 + 12);
}

// The bar is the window less a gap on each side; the line is what the song, the times and their mirror leave of it.
double CentredLine(const th::Theme& theme, double width) {
    return width - 2 * 8 - 4 * Sides(ValueAtWidth(theme, ".scrubber", "Margin", width))[0];
}

TEST_CASE(Builtins_CentreBarKeepsALongEnoughLineAtEveryWidth) {
    th::Theme theme = CentreBar();
    for (double width = 961; width <= 1900; width += 1) CHECK(CentredLine(theme, width) >= 0.2 * width);
    // The song's room at its widest: the line stays as wide as the buttons over it.
    th::LoadOptions options;
    options.songRoom = "widest";
    th::Theme widest = CentreBar("", options);
    for (double width = 861; width <= 1900; width += 1) CHECK(CentredLine(widest, width) >= 150);
}

// Apple Music shows the times only while the pointer is over the song; under the buttons both always show, the
// elapsed time at the line's left end and the length at its right end, as far from the bar's edges.
TEST_CASE(Builtins_CentreBarShowsBothTimesAlways) {
    th::Theme theme = CentreBar();
    CHECK(theme.problems.empty());
    for (const char* time : {".current-time", ".duration"}) {
        CHECK(ValueAtWidth(theme, time, "Visibility", 1500) == "Visible");
        CHECK(ValueAtWidth(theme, time, "Opacity", 1500) == "1");
    }
    for (double width : kBarWidths) {
        CHECK(Sides(ValueAtWidth(theme, ".duration", "Margin", width))[2] ==
              Sides(ValueAtWidth(theme, ".current-time", "Margin", width))[0]);
    }
}

TEST_CASE(Variables_RootBlockAndVar) {
    MemoryFiles files;
    files.files["user.css"] =
        ":root {\n"
        "    --accent: #FF112233;\n"
        "    --pad: 4px;\n"
        "    --both: var(--pad) 8px;\n"
        "    color: red;\n"
        "}\n"
        "Page { background: var(--accent); padding: var(--both); }\n"
        "Grid { background: var(--absent, #FF445566); }\n"
        "TextBlock { color: var(--absent); --local: 1; }\n"
        "Border { margin: VAR(--later); }\n"
        ":root { --later: 2; }\n";
    th::Theme theme = Load(files);

    std::map<std::string, std::string> values;
    for (const th::Assignment& assignment : theme.assignments) values[assignment.selector.text + " " + assignment.property] = assignment.value.text;
    CHECK(values["Page Background"] == "#FF112233");
    CHECK(values["Page Padding"] == "8,4,8,4");
    CHECK(values["Grid Background"] == "#FF445566");
    CHECK(values["Border Margin"] == "2,2,2,2");  // a :root further down still counts, as in CSS
    CHECK(!values.count("TextBlock Foreground"));
    CHECK(theme.variables["pad"] == "4px");

    CHECK(!ProblemContaining(theme, "user.css line 5: \"color\" inside :root").empty());
    CHECK(!ProblemContaining(theme, "variable \"--absent\" is not defined").empty());
    CHECK(!ProblemContaining(theme, "variable \"--local\" outside :root").empty());

    std::string problem;
    CHECK(!th::SubstituteVariables("var(--x", {}, &problem).has_value());
    CHECK(problem.find("parenthesis") != std::string::npos);
    CHECK(!th::SubstituteVariables("var(x)", {}, &problem).has_value());
    CHECK(th::SubstituteVariables("var(--a, var(--b, 3))", {}).value_or("") == "3");
}

TEST_CASE(Engine_MediaRulesFollowTheWindowSize) {
    MemoryFiles files;
    files.files["user.css"] =
        "Grid { width: 10 }\n"
        "@media (max-width: 800px) { Grid { width: 20 } TextBlock { color: #FF00FF00 } }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    th::NodeId grid = tree.Add(-1, "Grid", "", {{"Width", {th::ValueKind::Length, "5"}}});
    th::NodeId text = tree.Add(0, "TextBlock", "", {{"Foreground", Brush("#FF111111")}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    tree.size = th::ViewSize{1000, 700};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(grid, "Width").text == "10");
    CHECK(tree.Shown(text, "Foreground").text == "#FF111111");
    CHECK(tree.watched.size() == 1 && tree.watched[0].maxWidth == 800);

    tree.size = th::ViewSize{700, 700};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(grid, "Width").text == "20");
    CHECK(tree.Shown(text, "Foreground").text == "#FF00FF00");

    // Wider again: the rule outside @media wins back, and the colour no rule gives any more goes back.
    tree.size = th::ViewSize{1000, 700};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(grid, "Width").text == "10");
    CHECK(tree.Shown(text, "Foreground").text == "#FF111111");

    engine.Restore(tree);
    CHECK(tree.Shown(grid, "Width").text == "5");
}

TEST_CASE(Engine_TheFoldedSidebarQueryFollowsASidebarAmpifyKeepsFolded) {
    MemoryFiles files;
    files.files["user.css"] =
        "@media (max-width: 1324px) { Grid { width: 20 } }\n"
        "@media (min-width: 1325px) { TextBlock { width: 30 } }\n"
        "@media (max-width: 1100px) { Border { width: 40 } }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    th::NodeId grid = tree.Add(-1, "Grid", "", {{"Width", {th::ValueKind::Length, "5"}}});
    th::NodeId text = tree.Add(0, "TextBlock", "", {{"Width", {th::ValueKind::Length, "5"}}});
    th::NodeId border = tree.Add(0, "Border", "", {{"Width", {th::ValueKind::Length, "5"}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    tree.size = th::ViewSize{1600, 900};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(grid, "Width").text == "5");
    CHECK(tree.Shown(text, "Width").text == "30");

    // apple.sidebar = hover: the sidebar is folded at every width, so the theme's folded rules hold and its open ones
    // do not; a query on another width still reads the window.
    tree.size = th::ViewSize{1600, 900, true};
    engine.Apply(theme, tree);
    CHECK(tree.Shown(grid, "Width").text == "20");
    CHECK(tree.Shown(text, "Width").text == "5");
    CHECK(tree.Shown(border, "Width").text == "5");
    CHECK(tree.watched.size() == 3 && tree.watched[1].Matches(1600, 900) && !tree.watched[1].Matches(1600, 900, true));
    CHECK(tree.watched.size() == 3 && tree.watched[0].Matches(1600, 900, true) && !tree.watched[2].Matches(1600, 900, true));
}

TEST_CASE(Variables_RefuseATextThatGrowsWithoutEnd) {
    const std::string half(40 * 1024, 'x');
    std::string problem;
    CHECK(th::SubstituteVariables("var(--a)", {{"a", half}}) == half);
    CHECK(!th::SubstituteVariables("var(--a) var(--a)", {{"a", half}}, &problem));
    CHECK(problem.find("too long") != std::string::npos);
}

TEST_CASE(Calc_ComputesLengthsFromVariables) {
    MemoryFiles files;
    files.files["user.css"] =
        ":root { --gap: 12; --double: calc(var(--gap) * 2); }\n"
        "Grid { margin: var(--gap) calc(var(--gap) * -1) var(--gap) var(--double); }\n"
        "Border { padding: calc(1px * 2px); }\n";
    th::Theme theme = Load(files);

    std::map<std::string, std::string> values;
    for (const th::Assignment& assignment : theme.assignments) values[assignment.selector.text + " " + assignment.property] = assignment.value.text;
    CHECK(values["Grid Margin"] == "24,12,-12,12");
    CHECK(!values.count("Border Padding"));
    CHECK(!ProblemContaining(theme, "user.css line 3: calc() multiplies two lengths").empty());

    CHECK(th::EvaluateCalc("4 calc(10 - 2 * 3) calc((1 + 2) * 3px)").value_or("") == "4 4 9px");
    CHECK(th::EvaluateCalc("CALC(7 / 2)").value_or("") == "3.5");

    std::string missing;
    CHECK(th::ResolveValue("calc(var(--Gap) * 2px)", {{"gap", "3"}}).value_or("") == "6px");
    CHECK(!th::ResolveValue("calc(var(--missing) * 2)", {}, &missing));
    CHECK(missing.find("--missing") != std::string::npos);
    CHECK(th::EvaluateCalc("calc(calc(0.1 + 0.2) * 10ms)").value_or("") == "3ms");
    CHECK(th::EvaluateCalc("#FF112233").value_or("") == "#FF112233");
    CHECK(th::EvaluateCalc("calc(-(1 + 2) * 2px) calc(+4)").value_or("") == "-6px 4");
    CHECK(!th::EvaluateCalc("calc(inf * 2)").has_value());
    // The smaller or the larger of several lengths, for a corner that must stay under half a column.
    CHECK(th::EvaluateCalc("calc(min(24px, 16px)) calc(max(2px, 3px + 1px))").value_or("") == "16px 4px");
    CHECK(th::EvaluateCalc("calc(min(10px, 2 * 8px, 30px))").value_or("") == "10px");

    std::string problem;
    CHECK(!th::EvaluateCalc("calc(min(1px, 2ms))", &problem).has_value());
    CHECK(problem == "min() compares ms with px");
    CHECK(!th::EvaluateCalc("calc(1 / 0)", &problem).has_value());
    CHECK(problem == "calc() divides by zero");
    CHECK(!th::EvaluateCalc("calc(4px / 2px)", &problem).has_value());
    CHECK(!th::EvaluateCalc("calc(1px + 2ms)", &problem).has_value());
    CHECK(problem == "calc() adds ms to px");
    CHECK(!th::EvaluateCalc("calc(1 +)", &problem).has_value());
    CHECK(!th::EvaluateCalc("calc(2", &problem).has_value());
    CHECK(problem.find("parenthesis") != std::string::npos);
}

TEST_CASE(Calc_RefusesBracketsNestedWithoutEnd) {
    auto nested = [](const std::string& open, size_t depth) {
        std::string text = "calc(";
        for (size_t i = 0; i < depth; i++) text += open;
        text += "1px";
        return text + std::string(depth, ')') + ")";
    };
    std::string problem;
    CHECK(!th::EvaluateCalc(nested("(", 200000), &problem));
    CHECK(problem.find("nested") != std::string::npos);
    CHECK(!th::EvaluateCalc(nested("min(", 200000), &problem));
    CHECK(th::EvaluateCalc(nested("(", 20)).value_or("") == "1px");
    CHECK(th::EvaluateCalc("calc(" + std::string(200001, '-') + "1px)").value_or("") == "-1px");
}

TEST_CASE(Fonts_RolesFromRootBlockAndDefaults) {
    MemoryFiles files;
    files.files["user.css"] =
        ":root {\n"
        "    --font-title: \"Segoe UI Variable Display\";\n"
        "    --font-title-weight: bold;\n"
        "    --font-title-size: 30px;\n"
        "    --font-text: Inter;\n"
        "    --font-body-weight: heavy;\n"
        "}\n"
        "TextBlock#Title { font-role: title; }\n"
        "TextBlock { font-family: var(--font-text); }\n"
        "Grid { font-role: nothing; }\n";
    th::Theme theme = Load(files);

    std::optional<th::FontStyle> title = th::ResolveFontRole(&theme, "title");
    CHECK(title.has_value());
    if (title) {
        CHECK(title->role == "title");
        CHECK(title->family == "Segoe UI Variable Display");
        CHECK(title->weight == "700");
        CHECK(title->size == "30");
        CHECK(title->fromTheme);
    }
    std::optional<th::FontStyle> body = th::ResolveFontRole(&theme, "body");
    CHECK(body && body->family == "Inter" && body->weight == "400" && body->size == "14");
    std::optional<th::FontStyle> caption = th::ResolveFontRole(nullptr, "caption");
    CHECK(caption && !caption->fromTheme && caption->size == "12");
    CHECK(!th::ResolveFontRole(&theme, "unknown").has_value());

    int titleParts = 0;
    for (const th::Assignment& assignment : theme.assignments) {
        if (assignment.selector.text == "TextBlock#Title") titleParts++;
        if (assignment.selector.text == "TextBlock") CHECK(assignment.value.text == "Inter");
    }
    CHECK(titleParts == 3);
    CHECK(!ProblemContaining(theme, "--font-body-weight").empty());
    CHECK(!ProblemContaining(theme, "font role \"nothing\" is unknown").empty());

    std::optional<ampify::Json> json = ampify::Json::Parse(th::FontRolesJson(&theme));
    CHECK(json.has_value());
    if (json) {
        const ampify::Json* role = json->Find("title");
        CHECK(role && role->Find("family") && *role->Find("family")->AsString() == "Segoe UI Variable Display");
        CHECK(role && role->Find("weight") && *role->Find("weight")->AsNumber() == 700);
        CHECK(role && role->Find("fromTheme") && *role->Find("fromTheme")->AsBool());
        CHECK(json->Find("display") != nullptr);  // a default role is listed too
    }
}

TEST_CASE(Snippets_LoadWithTheColoursOfTheTheme) {
    MemoryFiles themeFiles;
    themeFiles.files["colors.ini"] = "[Base]\nAccent = FF0000\n";
    themeFiles.files["user.css"] = ":root { --font-title: Bahnschrift; }\n";
    th::Theme theme = Load(themeFiles);

    MemoryFiles files;
    files.files["colors.ini"] = "[Base]\nAccent = 00FF00\n";
    files.files["resources.xaml"] = "<ResourceDictionary xmlns=\"x\">\n  <!-- nothing -->\n</ResourceDictionary>";
    files.files["user.css"] = "Page { background: $Accent; }\nTextBlock { font-role: title; }\n";
    th::Theme snippet = LoadSnippetFrom(files, "s1", &theme);
    CHECK(snippet.usable);
    CHECK(snippet.resourceDictionary.empty());  // an empty dictionary is not merged
    CHECK(!ProblemContaining(snippet, "colors.ini ignored").empty());
    MemoryFiles spicetify;
    spicetify.files["color.ini"] = "[Base]\nmain = 000000\n";
    spicetify.files["user.css"] = "Page { opacity: 0.5; }\n";
    CHECK(!ProblemContaining(LoadSnippetFrom(spicetify, "s2", &theme), "color.ini ignored").empty());
    CHECK(!snippet.assignments.empty());
    if (!snippet.assignments.empty()) {
        CHECK(snippet.assignments[0].value.text == "#FFFF0000");  // the theme's colour
        CHECK(snippet.assignments[0].source == "snippets/s1/user.css");
        CHECK(snippet.assignments[1].value.text == "Bahnschrift");  // the theme's font role
    }

    // Without a theme, $names have nothing to read.
    th::Theme alone = LoadSnippetFrom(files, "s1", nullptr);
    CHECK(!ProblemContaining(alone, "is not in [colors]").empty());

    MemoryFiles refused;
    refused.files["resources.xaml"] = "<ResourceDictionary><X x:Key=\"Secret\"/></ResourceDictionary>";
    std::set<std::string> allowed{"Accent"};
    th::LoadOptions options;
    options.allowedKeys = &allowed;
    CHECK(!LoadSnippetFrom(refused, "s2", &theme, options).usable);

    // Without resource-keys.txt, the known colour keys are the list.
    CHECK(!LoadSnippetFrom(refused, "s2", &theme).usable);
    MemoryFiles colour;
    colour.files["resources.xaml"] =
        "<ResourceDictionary><SolidColorBrush x:Key=\"SliderTrackValueFill\" Color=\"Red\"/></ResourceDictionary>";
    th::Theme known = LoadSnippetFrom(colour, "s4", &theme);
    CHECK(known.usable);
    CHECK(ProblemContaining(known, "resources.xaml").empty());

    MemoryFiles empty;
    empty.files["manifest.json"] = "{}";
    CHECK(!LoadSnippetFrom(empty, "s3", &theme).usable);
}

TEST_CASE(Snippets_EnabledInIdOrderAndDictionariesCombined) {
    ampify::Settings settings;
    settings.Set("snippets.zeta.enabled", "1");
    settings.Set("snippets.alpha.enabled", "true");
    settings.Set("snippets.beta.enabled", "0");
    settings.Set("snippets.ghost.enabled", "1");  // not installed
    CHECK((th::EnabledSnippets(settings, {"zeta", "beta", "alpha"}) == std::vector<std::string>{"alpha", "zeta"}));

    std::string theme = "<?xml version=\"1.0\"?><ResourceDictionary><A x:Key=\"K\"/></ResourceDictionary>";
    std::string snippet = "<ResourceDictionary><B x:Key=\"K\"/></ResourceDictionary>";
    CHECK(th::CombineDictionaries({theme}) == theme);
    CHECK(th::CombineDictionaries({"", "<ResourceDictionary/>"}).empty());
    std::string combined = th::CombineDictionaries({theme, "<ResourceDictionary/>", snippet});
    CHECK(combined.find("<ResourceDictionary.MergedDictionaries>") != std::string::npos);
    CHECK(combined.find("<?xml") == std::string::npos);
    CHECK(combined.find("<A x:Key") < combined.find("<B x:Key"));  // the snippet comes last, so it wins

    ampify::test::ScratchDir folderDir("snippet-list");
    std::string folder = folderDir.string();
    WriteFile(std::filesystem::path(folder) / "b" / "user.css", "Page { opacity: 1; }");
    WriteFile(std::filesystem::path(folder) / "a" / "resources.xaml", "<ResourceDictionary/>");
    WriteFile(std::filesystem::path(folder) / "c" / "notes.txt", "not a snippet");
    CHECK((th::ListSnippetFolders(folder) == std::vector<std::string>{"a", "b"}));
}

TEST_CASE(Snippets_BeatTheThemeInIdOrder) {
    MemoryFiles themeFiles;
    themeFiles.files["user.css"] = "Grid#Bar { background: #FF111111; }\nPage { background: #FF101010; }\n";
    th::Theme theme = Load(themeFiles);

    MemoryFiles first;
    first.files["user.css"] = "Grid { background: #FF222222; }\nPage { background: #FF202020; }\n";
    MemoryFiles second;
    second.files["user.css"] = "Page { background: #FF303030; }\n";
    std::vector<std::shared_ptr<const th::Theme>> snippets{Shared(LoadSnippetFrom(first, "a", &theme)),
                                                           Shared(LoadSnippetFrom(second, "b", &theme))};

    th::Theme composed = th::ComposeTheme(&theme, snippets, nullptr);
    CHECK(composed.name == "test + a, b");

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(composed, tree);
    CHECK(tree.elements[1].properties["Background"].text == "#FF222222");  // a snippet type beats a theme #name
    CHECK(tree.elements[0].properties["Background"].text == "#FF303030");  // b comes after a
    CHECK(log.str().find("(snippets/b/user.css line 1)") != std::string::npos);
}

// A snippet that shows the artwork behind the pages turns the theme's solid cards into a veil over it (Album colours).
TEST_CASE(Snippets_PaintTheCardsOfTheMode) {
    MemoryFiles themeFiles;
    themeFiles.files["colors.ini"] = "[Night]\nSolidBackgroundFillColorBaseBrush = 1E1A22\n"
                                     "CardBackgroundFillColorDefaultBrush = 2A2530\nCardStrokeColorDefaultBrush = 3D3644\n";
    th::Theme theme = Load(themeFiles);
    auto cardWith = [&](const char* css) {
        MemoryFiles files;
        files.files["user.css"] = css;
        th::Theme composed = th::ComposeTheme(&theme, {Shared(LoadSnippetFrom(files, "a", &theme))}, nullptr);
        std::string card, stroke;
        for (const th::ResourceOverride& brush : composed.resources) {
            if (brush.key == "CardBackgroundFillColorDefaultBrush") card = brush.value.text;
            if (brush.key == "CardStrokeColorDefaultBrush") stroke = brush.value.text;
        }
        CHECK(card == stroke || card == "#FF2A2530");
        return card;
    };
    CHECK(cardWith(":root { --card-background: light-dark(#80FFFFFF, #14FFFFFF); }") == "#14FFFFFF");
    CHECK(cardWith(":root { --card-background: light-dark(#80FFFFFF, none); }") == "#FF2A2530");
    CHECK(cardWith("Page { opacity: 1; }") == "#FF2A2530");
    CHECK(cardWith(":root { --card-background: $SolidBackgroundFillColorBaseBrush; }") == "#FF1E1A22");
}

// A theme's own equalizer in the display and the equalizer snippet on: the theme's stays as the theme draws it, and the
// snippet's bars still go where the theme has none.
TEST_CASE(Snippets_LeaveAThemesOwnDecorInPlace) {
    DecorPage page;
    th::Theme theme = page.Css("#Bar::before { content: bars(20); color: #FFFF8800; width: 116px; }\n");
    MemoryFiles snippetFiles;
    snippetFiles.files["user.css"] = "#Bar::before { content: bars(10, line); opacity: 0.25; visibility: collapsed; }\n"
                                     "#Bar::after { content: bars(8); }\n";
    std::vector<std::shared_ptr<const th::Theme>> snippets{Shared(LoadSnippetFrom(snippetFiles, "eq", &theme))};
    th::Theme composed = th::ComposeTheme(&theme, snippets, nullptr);

    th::ThemeEngine::Report report = page.engine.Apply(composed, page.tree);
    CHECK(report.refused == 0);
    auto before = page.tree.decors.find({page.bar, th::PseudoElement::Before});
    CHECK(before != page.tree.decors.end() && before->second.image == "bars:20");
    CHECK(before != page.tree.decors.end() && before->second.properties.size() == 2);  // Foreground and Width only
    const th::Decor* after = page.After();
    CHECK(after && after->image == "bars:8");

    // A snippet with no content of its own still tunes the theme's decor.
    MemoryFiles tuning;
    tuning.files["user.css"] = "#Bar::before { opacity: 0.5; }\n";
    std::vector<std::shared_ptr<const th::Theme>> tuned{Shared(LoadSnippetFrom(tuning, "fade", &theme))};
    page.engine.Apply(th::ComposeTheme(&theme, tuned, nullptr), page.tree);
    before = page.tree.decors.find({page.bar, th::PseudoElement::Before});
    CHECK(before != page.tree.decors.end() && before->second.properties.size() == 3);

    // With the theme's decor off (its setting, `content: none`), the snippet's takes the slot.
    th::Theme bare = page.Css("#Bar::before { content: none; }\n");
    std::vector<std::shared_ptr<const th::Theme>> again{Shared(LoadSnippetFrom(snippetFiles, "eq", &bare))};
    page.engine.Apply(th::ComposeTheme(&bare, again, nullptr), page.tree);
    before = page.tree.decors.find({page.bar, th::PseudoElement::Before});
    CHECK(before != page.tree.decors.end() && before->second.image == "bars:10:line:100");
}

// Snippets alone follow Apple Music's own mode: the equalizer's white turned to dark ink on Apple's dark display,
// because no theme read as light.
TEST_CASE(Snippets_WithNoThemeFollowAppleMusicsScheme) {
    MemoryFiles files;
    files.files["user.css"] = "@media (prefers-color-scheme: light) { #Bar { background: #FF111111; } }\n"
                              "@media (prefers-color-scheme: dark) { #Bar { background: #FFEEEEEE; } }\n";
    std::vector<std::shared_ptr<const th::Theme>> snippets{Shared(LoadSnippetFrom(files, "s", nullptr))};
    th::Theme composed = th::ComposeTheme(nullptr, snippets, nullptr);

    // @media waits for the window's size: give each page one.
    DecorPage dark;
    dark.tree.size = th::ViewSize{1400, 900};
    dark.tree.resources["SolidBackgroundFillColorBaseBrush"] = Brush("#FF202020");
    dark.engine.Apply(composed, dark.tree);
    CHECK(dark.tree.Shown(dark.bar, "Background").text == "#FFEEEEEE");

    DecorPage light;
    light.tree.size = th::ViewSize{1400, 900};
    light.tree.resources["SolidBackgroundFillColorBaseBrush"] = Brush("#FFF3F3F3");
    light.engine.Apply(composed, light.tree);
    CHECK(light.tree.Shown(light.bar, "Background").text == "#FF111111");

    DecorPage unknown;  // no colour to read: light, as before
    unknown.tree.size = th::ViewSize{1400, 900};
    unknown.engine.Apply(composed, unknown.tree);
    CHECK(unknown.tree.Shown(unknown.bar, "Background").text == "#FF111111");
}

// A mascot from one snippet and a thick line from another: the room is worked out for both together, or the last
// snippet's height would win while the first one's shift pushed the line out of the display.
TEST_CASE(Snippets_AMascotAndAThickLineShareTheLinesRoom) {
    MemoryFiles mascot;
    mascot.files["cat.gif"] = "GIF89a";
    mascot.files["user.css"] = ".scrubber Grid#HorizontalTemplate::after { content: url(\"cat.gif\"); }\n";
    MemoryFiles thick;
    thick.files["user.css"] = ".scrubber Rectangle#HorizontalTrackRect { height: 6; }\n";
    std::vector<std::shared_ptr<const th::Theme>> snippets{Shared(LoadSnippetFrom(mascot, "a", nullptr)),
                                                           Shared(LoadSnippetFrom(thick, "b", nullptr))};

    th::Theme composed = th::ComposeTheme(nullptr, snippets, nullptr);
    auto shown = [&](std::string_view property) {
        const th::Assignment* best = nullptr;
        for (const th::Assignment& assignment : composed.assignments) {
            if (assignment.selector.text != ".scrubber" || assignment.property != property) continue;
            if (!best || assignment.layer >= best->layer) best = &assignment;
        }
        return best ? best->value.text : std::string("ABSENT");
    };
    CHECK(shown("Height") == "18");
    CHECK(shown("RenderTransform") == "1,1,0,0,9");
    int heights = 0;
    for (const th::Assignment& assignment : composed.assignments) {
        if (assignment.selector.text == ".scrubber" && assignment.property == "Height") heights++;
    }
    CHECK(heights == 1);
}

TEST_CASE(Session_SnippetsComeAndGoWithoutTouchingTheTheme) {
    MemoryFiles themeFiles;
    themeFiles.files["user.css"] = "Page { background: #FF101010; }\n";
    auto theme = Shared(Load(themeFiles));

    MemoryFiles snippetFiles;
    snippetFiles.files["user.css"] = "Page { background: #FF999999; }\n#Hide { visibility: collapsed; }\nGrid { bad: 1; }\n";
    auto snippet = Shared(LoadSnippetFrom(snippetFiles, "calm", theme.get()));

    FakeTree tree = MakePage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);

    th::SessionRequest request;
    request.themeId = "test";
    request.theme = theme;
    request.snippets = {snippet};
    request.generation = 1;
    session.Tick(tree, request);
    CHECK(tree.elements[0].properties["Background"].text == "#FF999999");
    CHECK(tree.elements[4].properties["Visibility"].text == "Collapsed");
    CHECK(log.str().find("Snippet \"calm\" loaded") != std::string::npos);
    CHECK(log.str().find("Snippet \"calm\": snippets/calm/user.css line 3: property \"bad\" is unknown") !=
          std::string::npos);
    CHECK(session.Applied() && session.Applied()->name == "test + calm");

    // The snippet is switched off: the worker sends a new generation without it.
    request.snippets.clear();
    request.generation = 2;
    session.Tick(tree, request);
    CHECK(tree.elements[0].properties["Background"].text == "#FF101010");  // the theme again
    CHECK(tree.elements[4].properties["Visibility"].text == "Visible");     // the original again

    // A snippet without a theme still applies.
    th::SessionRequest alone;
    alone.snippets = {snippet};
    alone.generation = 3;
    session.Tick(tree, alone);
    CHECK(session.Active());
    CHECK(tree.elements[0].properties["Background"].text == "#FF999999");

    th::SessionRequest none;
    none.generation = 4;
    session.Tick(tree, none);
    CHECK(!session.Active());
    CHECK(tree.elements[0].properties["Background"].text == "#FF000000");
}

TEST_CASE(Scheme_ScheduleParsesAndPicksByTime) {
    th::Schedule schedule = th::ParseSchedule("19:00=Dark, 7:00=Light; bad, 25:00=X, 12:30=, 07:00=Day");
    CHECK(schedule.entries.size() == 2);
    CHECK(schedule.problems.size() == 4);  // bad, 25:00, 12:30= and 07:00 given twice
    if (schedule.entries.size() == 2) {
        CHECK(schedule.entries[0].minute == 7 * 60);
        CHECK(schedule.entries[0].scheme == "Day");  // the last 07:00 counts
    }
    CHECK(th::ScheduledScheme(schedule, 6 * 60 + 59) == "Dark");  // the evening entry still holds before 07:00
    CHECK(th::ScheduledScheme(schedule, 7 * 60) == "Day");
    CHECK(th::ScheduledScheme(schedule, 18 * 60 + 59) == "Day");
    CHECK(th::ScheduledScheme(schedule, 23 * 60 + 59) == "Dark");
    CHECK(th::ScheduledScheme(th::ParseSchedule(""), 600).empty());
}

TEST_CASE(Scheme_DarkByNameKnowsDarkNightLightAndDayOnly) {
    CHECK(th::DarkByName("Base") == std::nullopt);
    CHECK(th::DarkByName("") == std::nullopt);
    CHECK(th::DarkByName("Sombre") == std::nullopt);  // English names only, as the header says
    CHECK(th::DarkByName("Dark") == std::optional<bool>(true));
    CHECK(th::DarkByName("Midnight dark") == std::optional<bool>(true));
    CHECK(th::DarkByName("Light") == std::optional<bool>(false));
    CHECK(th::DarkByName("day") == std::optional<bool>(false));
}

TEST_CASE(Theme_DarkComesFromTheBackgroundThenTheSchemeName) {
    auto darkOf = [](const std::string& colors) {
        MemoryFiles files;
        files.files["colors.ini"] = colors;
        return Load(files, {}).dark;
    };
    CHECK(darkOf("[Night]\nAccentFillColorDefaultBrush = 0A84FF\n") == std::optional<bool>(true));
    CHECK(darkOf("[Light]\nAccentFillColorDefaultBrush = 0A84FF\n") == std::optional<bool>(false));
    CHECK(darkOf("[Base]\nAccentFillColorDefaultBrush = 0A84FF\n") == std::nullopt);  // Apple Music keeps its own
    CHECK(darkOf("[Light]\nApplicationPageBackgroundThemeBrush = 000000\n") == std::optional<bool>(true));
}

TEST_CASE(Theme_DarkFollowsTheBackgroundsContrastWithText) {
    auto darkOn = [](const std::string& background) {
        MemoryFiles files;
        files.files["colors.ini"] = "[Base]\nApplicationPageBackgroundThemeBrush = " + background + "\n";
        return Load(files, {}).dark;
    };
    CHECK(darkOn("FF0000") == std::optional<bool>(false));  // black text reads better than white on pure red
    CHECK(darkOn("0000FF") == std::optional<bool>(true));
    CHECK(darkOn("767676") == std::optional<bool>(false));
    CHECK(darkOn("757575") == std::optional<bool>(true));
}

TEST_CASE(Theme_NamesItsSourcesInEnglish) {
    MemoryFiles files;
    files.files["color.ini"] = "[Base]\nmain = 101010\ntext = FFFFFF\n";
    th::Theme theme = Load(files);
    bool translated = std::any_of(theme.assignments.begin(), theme.assignments.end(), [](const th::Assignment& a) {
        return a.source == "color.ini (Spicetify translation)";
    });
    CHECK(translated);

    th::Theme layout;
    CHECK(th::ComposeTheme(nullptr, {}, &layout).name == "layout");
}

TEST_CASE(Scheme_WindowMaterialReadsTheThemesVariable) {
    CHECK(th::WindowMaterialOf("mica") == std::optional<th::WindowMaterial>(th::WindowMaterial::Mica));
    CHECK(th::WindowMaterialOf(" Mica-Alt ") == std::optional<th::WindowMaterial>(th::WindowMaterial::MicaAlt));
    CHECK(th::WindowMaterialOf("acrylic") == std::optional<th::WindowMaterial>(th::WindowMaterial::Acrylic));
    CHECK(th::WindowMaterialOf("none") == std::nullopt);
    CHECK(th::WindowMaterialOf("") == std::nullopt);
    CHECK(th::WindowMaterialOf("glass") == std::nullopt);
}

namespace {

th::Assignment GlassAssignment(std::string property, th::ValueKind kind, std::string text) {
    th::Assignment assignment;
    assignment.property = std::move(property);
    assignment.value = {kind, std::move(text)};
    return assignment;
}

th::Theme GlassTheme() {
    th::Animation endless;
    endless.durationMs = 90000;
    endless.iterations = 0;
    th::Animation once;
    once.durationMs = 300;
    th::Theme theme;
    theme.assignments = {GlassAssignment("Background", th::ValueKind::Acrylic, "#FF141822;0.72"),
                         GlassAssignment("Shadow", th::ValueKind::Shadow, "28"),
                         GlassAssignment("Animation", th::ValueKind::Animation, th::EncodeAnimations({endless})),
                         GlassAssignment("Animation", th::ValueKind::Animation, th::EncodeAnimations({endless, once})),
                         GlassAssignment("Background", th::ValueKind::Color, "#FF000000")};
    return theme;
}

}  // namespace

TEST_CASE(Glass_LevelReadsTheSetting) {
    CHECK(th::GlassLevelOf("eco") == th::GlassLevel::Eco);
    CHECK(th::GlassLevelOf(" Balanced ") == th::GlassLevel::Balanced);
    CHECK(th::GlassLevelOf("full") == th::GlassLevel::Full);
    CHECK(th::GlassLevelOf("") == th::GlassLevel::Full);
    CHECK(th::GlassLevelOf("max") == th::GlassLevel::Full);
}

TEST_CASE(Glass_ArtworkCrossFadesExceptInEcoOrWithoutAnimations) {
    CHECK(th::ArtworkFadeMs(th::GlassLevel::Full, true) == th::kArtworkFadeMs);
    CHECK(th::ArtworkFadeMs(th::GlassLevel::Balanced, true) == th::kArtworkFadeMs);
    CHECK(th::ArtworkFadeMs(th::GlassLevel::Eco, true) == 0);
    CHECK(th::ArtworkFadeMs(th::GlassLevel::Full, false) == 0);
    CHECK(th::kArtworkFadeMs >= 400 && th::kArtworkFadeMs <= 600);
}

TEST_CASE(Glass_FullKeepsTheThemeAsWritten) {
    th::Theme theme = GlassTheme();
    th::ApplyGlassLevel(theme, th::GlassLevel::Full);
    th::Theme written = GlassTheme();
    CHECK(theme.assignments.size() == written.assignments.size());
    if (theme.assignments.size() != written.assignments.size()) return;
    for (std::size_t i = 0; i < written.assignments.size(); i++) {
        CHECK(theme.assignments[i].value == written.assignments[i].value);
    }
}

TEST_CASE(Glass_BalancedStopsEndlessAnimationsAndShadows) {
    th::Theme theme = GlassTheme();
    th::ApplyGlassLevel(theme, th::GlassLevel::Balanced);
    CHECK(OwnRules(theme) == 3);
    if (theme.assignments.size() != 3) return;
    CHECK(theme.assignments[0].value.kind == th::ValueKind::Acrylic);
    CHECK(theme.assignments[1].property == "Animation");
    std::optional<std::vector<th::Animation>> kept = th::DecodeAnimations(theme.assignments[1].value.text);
    CHECK(kept && kept->size() == 1);
    if (!kept || kept->size() != 1) return;
    CHECK((*kept)[0].iterations == 1);
    CHECK(theme.assignments[2].value.text == "#FF000000");
}

TEST_CASE(Glass_BalancedKeepsAnAnimationOnTheBeatAndEcoDropsIt) {
    th::Animation pulse;
    pulse.durationMs = 1000;
    pulse.iterations = 0;
    pulse.onBeat = true;
    for (th::GlassLevel level : {th::GlassLevel::Balanced, th::GlassLevel::Eco}) {
        th::Theme theme;
        theme.assignments = {GlassAssignment("Animation", th::ValueKind::Animation, th::EncodeAnimations({pulse}))};
        th::ApplyGlassLevel(theme, level);
        CHECK(OwnRules(theme) == (level == th::GlassLevel::Balanced ? 1 : 0));
    }
}

TEST_CASE(Glass_EcoDropsTheBlurOfAFilterAndKeepsItsColours) {
    const std::string colours = th::FormatMatrix(th::GrayscaleMatrix(1));
    th::Theme theme;
    theme.assignments = {GlassAssignment("Blur", th::ValueKind::Blur, "8"),
                         GlassAssignment("Blur", th::ValueKind::Blur, "8,0.2,0.2," + colours),
                         GlassAssignment("Blur", th::ValueKind::Blur, "0,0,0," + colours),
                         GlassAssignment("Background", th::ValueKind::Acrylic, "#FF141822;0.3;glass,12,1.8")};
    th::ApplyGlassLevel(theme, th::GlassLevel::Eco);
    CHECK(theme.assignments.size() == 3);
    if (theme.assignments.size() != 3) return;
    CHECK(theme.assignments[0].value.text == "0,0,0," + colours);
    CHECK(theme.assignments[1].value.text == "0,0,0," + colours);
    // Liquid glass becomes a plain colour, as acrylic does.
    CHECK(theme.assignments[2].value.kind == th::ValueKind::Color);
}

TEST_CASE(ColorMatrix_FiltersMapColoursAsCssSays) {
    // A pixel through a matrix, straight alpha, 0 to 1.
    auto apply = [](const th::ColorMatrix& m, std::array<float, 4> in) {
        std::array<float, 4> out{};
        for (int c = 0; c < 4; c++) {
            out[c] = m[16 + c];
            for (int k = 0; k < 4; k++) out[c] += in[k] * m[k * 4 + c];
        }
        return out;
    };
    auto near = [](float a, float b) { return std::abs(a - b) < 1e-3f; };
    CHECK(th::IsIdentity(th::IdentityMatrix()));
    CHECK(th::IsIdentity(th::SaturateMatrix(1)) && th::IsIdentity(th::HueRotateMatrix(0)));
    CHECK(th::IsIdentity(th::ContrastMatrix(1)) && th::IsIdentity(th::InvertMatrix(0)));
    std::array<float, 4> red = apply(th::GrayscaleMatrix(1), {1, 0, 0, 1});
    CHECK(near(red[0], 0.2126f) && near(red[1], 0.2126f) && near(red[2], 0.2126f) && near(red[3], 1));
    std::array<float, 4> inverted = apply(th::InvertMatrix(1), {0.25f, 0.5f, 1, 0.5f});
    CHECK(near(inverted[0], 0.75f) && near(inverted[1], 0.5f) && near(inverted[2], 0) && near(inverted[3], 0.5f));
    std::array<float, 4> grey = apply(th::ContrastMatrix(2), {0.5f, 0.75f, 0.25f, 1});
    CHECK(near(grey[0], 0.5f) && near(grey[1], 1) && near(grey[2], 0));
    // Duotone: black to the dark ink, white to the light one.
    const th::Argb dark{0xFF, 0x10, 0x20, 0x80}, light{0xFF, 0xF0, 0xE0, 0x40};
    const th::ColorMatrix duotone = th::DuotoneMatrix(dark, light);
    std::array<float, 4> shadow = apply(duotone, {0, 0, 0, 1}), highlight = apply(duotone, {1, 1, 1, 1});
    CHECK(near(shadow[0], 0x10 / 255.0f) && near(shadow[2], 0x80 / 255.0f));
    CHECK(near(highlight[0], 0xF0 / 255.0f) && near(highlight[2], 0x40 / 255.0f));
    // Then: in order, the constant of the first going through the second.
    const th::ColorMatrix both = th::Then(th::InvertMatrix(1), th::BrightnessMatrix(0.5));
    std::array<float, 4> dimmed = apply(both, {0, 0, 0, 1});
    CHECK(near(dimmed[0], 0.5f) && near(dimmed[3], 1));
    std::optional<th::ColorMatrix> back = th::ParseMatrix(th::FormatMatrix(duotone));
    CHECK(back && th::FormatMatrix(*back) == th::FormatMatrix(duotone));
    CHECK(!th::ParseMatrix("1,2,3"));
}

TEST_CASE(Glass_EcoShowsAnAcrylicWindowAsMica) {
    th::Theme theme;
    theme.variables["window-material"] = "acrylic";
    CHECK(theme.Material() == std::optional<th::WindowMaterial>(th::WindowMaterial::Acrylic));
    th::ApplyGlassLevel(theme, th::GlassLevel::Balanced);
    CHECK(theme.Material() == std::optional<th::WindowMaterial>(th::WindowMaterial::Acrylic));  // balanced: the blur
    th::ApplyGlassLevel(theme, th::GlassLevel::Eco);
    CHECK(theme.Material() == std::optional<th::WindowMaterial>(th::WindowMaterial::Mica));  // eco: no blur
    theme.variables["window-material"] = "mica-alt";
    CHECK(theme.Material() == std::optional<th::WindowMaterial>(th::WindowMaterial::MicaAlt));
}

TEST_CASE(Glass_EveryLoaderLightensItsResultAndTheComposedThemeKeepsTheLevel) {
    MemoryFiles files;
    files.files["user.css"] = ":root { --window-material: acrylic; }\n.sidebar { box-shadow: 28px; }\n";
    th::LoadOptions options;
    options.glass = th::GlassLevel::Eco;
    th::Theme theme = Load(files, options);
    CHECK(theme.glass == th::GlassLevel::Eco && OwnRules(theme) == 0);
    th::Theme composed = th::ComposeTheme(&theme, {}, nullptr);
    CHECK(composed.Material() == std::optional<th::WindowMaterial>(th::WindowMaterial::Mica));

    MemoryFiles snippetFiles;
    snippetFiles.files["user.css"] = ".content { box-shadow: 12px; }\n";
    th::Theme snippet = th::LoadSnippet("s", "", snippetFiles, &theme, options);
    CHECK(snippet.glass == th::GlassLevel::Eco && snippet.assignments.empty());

    options.accent = th::Argb{0xFF, 0x0A, 0x84, 0xFF};
    CHECK(th::LoadAccentOnly(options).glass == th::GlassLevel::Eco);
}

TEST_CASE(Glass_BalancedKeepsAShadowThatRemovesDepth) {
    th::Theme theme;
    theme.assignments = {GlassAssignment("Shadow", th::ValueKind::Shadow, "0"),
                         GlassAssignment("Shadow", th::ValueKind::Shadow, "28")};
    th::ApplyGlassLevel(theme, th::GlassLevel::Balanced);
    CHECK(OwnRules(theme) == 1);
    if (theme.assignments.size() != 1) return;
    CHECK(theme.assignments[0].value.text == "0");
}

TEST_CASE(Glass_EcoDropsBlursButKeepsTheOnesThatRemoveThem) {
    th::Theme theme;
    theme.assignments = {GlassAssignment("Blur", th::ValueKind::Blur, "4"),
                         GlassAssignment("Blur", th::ValueKind::Blur, "10,0.3,0.3"),
                         GlassAssignment("Blur", th::ValueKind::Blur, "0")};
    th::ApplyGlassLevel(theme, th::GlassLevel::Balanced);
    CHECK(OwnRules(theme) == 3);  // balanced keeps blurs, as it keeps acrylic's
    th::ApplyGlassLevel(theme, th::GlassLevel::Eco);
    CHECK(OwnRules(theme) == 1);
    if (theme.assignments.size() != 1) return;
    CHECK(theme.assignments[0].value.text == "0");
}

TEST_CASE(Glass_EcoPaintsAcrylicAsAPlainColour) {
    th::Theme theme = GlassTheme();
    th::ApplyGlassLevel(theme, th::GlassLevel::Eco);
    CHECK(OwnRules(theme) == 3);
    if (theme.assignments.size() != 3) return;
    CHECK(theme.assignments[0].value.kind == th::ValueKind::Color);
    CHECK(theme.assignments[0].value.text == "#F7141822");  // the tint, more opaque: 0.72 + 0.25 of its alpha
}

TEST_CASE(Scheme_SystemModePicksByName) {
    CHECK(th::SystemScheme({"Base", "Dark"}, true) == "Dark");
    CHECK(th::SystemScheme({"Base", "Dark"}, false) == "Base");
    CHECK(th::SystemScheme({"Dark", "Light"}, false) == "Light");
    CHECK(th::SystemScheme({"Dark", "Light"}, true) == "Dark");
    CHECK(th::SystemScheme({"MidnightDark", "DayLight"}, false) == "DayLight");
    CHECK(th::SystemScheme({"Night", "Day"}, false) == "Day");
    CHECK(th::SystemScheme({"Only"}, true).empty());
    CHECK(th::SystemScheme({}, false).empty());
}

TEST_CASE(Scheme_ChoosePrefersTheScheduleThenAutoThenTheName) {
    std::vector<std::string> schemes{"Light", "Dark"};
    th::SchemeChoice choice = th::ChooseScheme("auto", "", schemes, {true, 600});
    CHECK(choice.scheme == "Dark");
    CHECK(choice.reason == "Windows dark mode");

    choice = th::ChooseScheme("Dark", "07:00=Light,19:00=Dark", schemes, {true, 12 * 60});
    CHECK(choice.scheme == "Light");
    CHECK(choice.reason == "schedule 07:00");

    choice = th::ChooseScheme("", "07:00=auto,22:00=Dark", schemes, {false, 9 * 60});
    CHECK(choice.scheme == "Light");
    CHECK(choice.reason == "schedule 07:00, Windows light mode");

    choice = th::ChooseScheme("dark", "", schemes, {false, 0});
    CHECK(choice.scheme == "Dark");  // the name as colors.ini writes it

    choice = th::ChooseScheme("auto", "", {"Only"}, {true, 0});
    CHECK(choice.scheme.empty());
    CHECK(!choice.problems.empty());

    choice = th::ChooseScheme("", "08:00=Sepia", schemes, {false, 9 * 60});
    CHECK(choice.scheme == "Sepia");
    CHECK(!choice.problems.empty());
}

TEST_CASE(Scheme_TheThemesDefaultComesAfterTheSettings) {
    std::vector<std::string> schemes{"Base", "Dark"};
    th::SchemeChoice choice = th::ChooseScheme("", "", schemes, {false, 600}, "Dark");
    CHECK(choice.scheme == "Dark");
    CHECK(choice.reason == "the theme's default");

    CHECK(th::ChooseScheme("Base", "", schemes, {false, 600}, "Dark").scheme == "Base");
    CHECK(th::ChooseScheme("", "07:00=Base", schemes, {false, 600}, "Dark").scheme == "Base");

    choice = th::ChooseScheme("", "", schemes, {false, 600});
    CHECK(choice.scheme.empty());
    CHECK(choice.reason == "first scheme");
}

TEST_CASE(Css_SettingBlocksGiveTheirRulesACondition) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@setting hide-radio {\n"
        "    #Radio { visibility: collapsed }\n"
        "    @media (max-width: 900px) { #Bar { width: 1 } }\n"
        "    :root { --gap: 4; }\n"
        "}\n"
        "@setting accent = \"Deep Pink\" { A { width: 2 } }\n"
        "@media (max-width: 500px) { @setting compact { B { width: 3 } } }\n"
        "C { width: 4 }\n"
        "@setting Bad Key { D { width: 5 } }\n"
        "@setting a { @setting b { E { width: 6 } } }\n");

    CHECK(sheet.rules.size() == 7);
    if (sheet.rules.size() != 7) return;
    CHECK(sheet.rules[0].settings.size() == 1 && sheet.rules[0].settings[0].key == "hide-radio" &&
          !sheet.rules[0].settings[0].value);
    CHECK(!sheet.rules[0].media);
    CHECK(sheet.rules[1].settings.size() == 1 && sheet.rules[1].media && sheet.rules[1].media->maxWidth == 900);
    CHECK(sheet.rules[2].root && sheet.rules[2].settings.size() == 1);
    CHECK(sheet.rules[3].settings.size() == 1 &&
          sheet.rules[3].settings[0].value == std::optional<std::string>("Deep Pink"));
    CHECK(sheet.rules[4].settings.size() == 1 && sheet.rules[4].media && sheet.rules[4].settings[0].key == "compact");
    CHECK(sheet.rules[5].settings.empty() && !sheet.rules[5].media);
    CHECK(sheet.rules[5].selectors[0].parts[0].type == "C");
    CHECK(sheet.rules[6].settings.size() == 2 && sheet.rules[6].settings[0].key == "a" &&
          sheet.rules[6].settings[1].key == "b");
    CHECK(sheet.problems.size() == 1);  // the bad key alone
}

TEST_CASE(Css_AStrayClosingBracketLosesOnlyItsDeclaration) {
    MemoryFiles files;
    files.files["user.css"] = "Border { margin: 4px); padding: 3px; width: 7px; }\n";
    th::Theme theme = Load(files);
    CHECK(Assigned(theme, "Border", "Padding") == "3,3,3,3");
    CHECK(Assigned(theme, "Border", "Width") == "7");
    CHECK(!ProblemContaining(theme, "4px)").empty());
}

TEST_CASE(Css_SettingNotEqualIsReadAsANegatedCondition) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@setting bar-height != 72 { A { width: 1 } }\n"
        "@setting accent != \"Deep Pink\" { B { width: 2 } }\n"
        "@setting accent = Blue { C { width: 3 } }\n"
        "@setting accent != { D { width: 4 } }\n");

    CHECK(sheet.rules.size() == 3);
    if (sheet.rules.size() != 3) return;
    CHECK(sheet.rules[0].settings[0].key == "bar-height" && sheet.rules[0].settings[0].negated);
    CHECK(sheet.rules[0].settings[0].value == std::optional<std::string>("72"));
    CHECK(sheet.rules[1].settings[0].negated &&
          sheet.rules[1].settings[0].value == std::optional<std::string>("Deep Pink"));
    CHECK(!sheet.rules[2].settings[0].negated);
    CHECK(sheet.problems.size() == 1);  // != with no value
}

namespace {

const char* kSettingsManifest = R"({"id": "test", "kind": "theme", "settings": [
    {"key": "radius", "label": "Corners", "type": "number", "min": 0, "max": 24, "default": 8},
    {"key": "hide-radio", "label": "Hide Radio", "type": "toggle", "default": false},
    {"key": "accent", "label": "Accent", "type": "choice", "options": ["Blue", "Pink"], "default": "Blue"}]})";

}  // namespace

TEST_CASE(Theme_SettingsBecomeVariablesAndSwitchTheirBlocks) {
    MemoryFiles files;
    files.files["manifest.json"] = kSettingsManifest;
    files.files["user.css"] =
        ":root { --corner: var(--setting-radius); }\n"
        "@setting accent = Blue { :root { --corner: 2; } }\n"
        "Border { corner-radius: var(--corner); }\n"
        "@setting hide-radio { #Radio { visibility: collapsed; } }\n"
        "@setting accent = pink { Button { background: #FF2D55; } }\n";

    th::Theme defaults = Load(files);
    CHECK(defaults.variables["setting-radius"] == "8");
    CHECK(defaults.variables["setting-hide-radio"] == "false");
    CHECK(defaults.variables["setting-accent"] == "Blue");
    CHECK(OwnRules(defaults) == 1);
    CHECK(defaults.variables["corner"] == "2");

    th::LoadOptions options;
    options.settings = {{"radius", "12"}, {"hide-radio", "true"}, {"accent", "Pink"}};
    th::Theme chosen = Load(files, options);
    CHECK(chosen.settings["hide-radio"] == "true");
    CHECK(OwnRules(chosen) == 3);
    bool corner = false, hidden = false, pink = false;
    for (const th::Assignment& assignment : chosen.assignments) {
        corner = corner || assignment.property == "CornerRadius";
        hidden = hidden || assignment.property == "Visibility";
        pink = pink || assignment.property == "Background";
    }
    CHECK(corner && hidden && pink);
    CHECK(chosen.variables["corner"] == "12");

    options.settings = {{"radius", "99"}, {"accent", "Green"}};  // out of bounds, not an option: the defaults
    th::Theme wrong = Load(files, options);
    CHECK(wrong.variables["setting-radius"] == "8");
    CHECK(wrong.variables["setting-accent"] == "Blue");
}

TEST_CASE(Theme_ANegatedSettingHoldsOnlyAwayFromItsValue) {
    MemoryFiles files;
    files.files["manifest.json"] = kSettingsManifest;
    files.files["user.css"] = "@setting radius != 8 { Border { width: var(--setting-radius); } }\n"
                              "@setting accent != BLUE { Button { background: #FF2D55; } }\n";

    CHECK(OwnRules(Load(files)) == 0);  // the defaults: 8 and Blue, compared without case

    th::LoadOptions options;
    options.settings = {{"radius", "12"}, {"accent", "Pink"}};
    CHECK(OwnRules(Load(files, options)) == 2);
}

TEST_CASE(Theme_NestedSettingBlocksMustAllHold) {
    MemoryFiles files;
    files.files["manifest.json"] = kSettingsManifest;
    files.files["user.css"] = "@setting accent = Pink { @setting radius != 8 { Border { width: 4; } } }\n";

    th::LoadOptions options;
    options.settings = {{"accent", "Pink"}};
    CHECK(OwnRules(Load(files, options)) == 0);  // the radius is still at its default
    options.settings = {{"radius", "12"}};
    CHECK(OwnRules(Load(files, options)) == 0);  // the accent is not Pink
    options.settings = {{"accent", "Pink"}, {"radius", "12"}};
    CHECK(OwnRules(Load(files, options)) == 1);

    files.files["user.css"] = "@setting accent = Pink { @setting wide { Border { width: 4; } } }\n";
    th::Theme unknown = Load(files, options);
    CHECK(OwnRules(unknown) == 0);
    CHECK(!ProblemContaining(unknown, "@setting wide").empty());
}

TEST_CASE(Theme_ASettingBlockForAnUndeclaredKeyIsReported) {
    MemoryFiles files;
    files.files["user.css"] = "@setting wide { Border { width: 10 } }\n";
    th::Theme theme = Load(files);
    CHECK(OwnRules(theme) == 0);
    CHECK(!ProblemContaining(theme, "@setting wide").empty());

    files.files["manifest.json"] = R"({"kind": "theme", "settings": [{"key": "a"}]})";
    CHECK(!ProblemContaining(Load(files), "manifest.json").empty());
}

TEST_CASE(Theme_ASnippetSeesTheSettingsOfTheActiveTheme) {
    MemoryFiles themeFiles;
    themeFiles.files["manifest.json"] = kSettingsManifest;
    themeFiles.files["user.css"] = "Page { opacity: 1; }\n";
    th::LoadOptions options;
    options.settings = {{"hide-radio", "true"}};
    th::Theme theme = Load(themeFiles, options);

    MemoryFiles snippetFiles;
    snippetFiles.files["user.css"] = "@setting hide-radio { #Radio { width: var(--setting-radius); } }\n";
    th::Theme snippet = th::LoadSnippet("calm", "C:/snippets/calm", snippetFiles, &theme);
    CHECK(snippet.assignments.size() == 1);
}

// Spinning artwork keeps the size a theme gives the artwork (Cosy's bar at the bottom), and its own without one.
TEST_CASE(Theme_ASnippetTakesUpAVariableTheThemeSetsUnderASetting) {
    MemoryFiles snippetFiles;
    snippetFiles.files["user.css"] = ":root { --disc: var(--artwork-size, 48); }\n#Radio { width: var(--disc); }\n";
    auto widthWith = [&](const char* hideRadio) {
        MemoryFiles themeFiles;
        themeFiles.files["manifest.json"] = kSettingsManifest;
        themeFiles.files["user.css"] = "@setting hide-radio { :root { --artwork-size: 72; } }\nPage { opacity: 1; }\n";
        th::LoadOptions options;
        options.settings = {{"hide-radio", hideRadio}};
        th::Theme theme = Load(themeFiles, options);
        th::Theme snippet = th::LoadSnippet("spin", "C:/snippets/spin", snippetFiles, &theme);
        return snippet.assignments.empty() ? std::string() : snippet.assignments[0].value.text;
    };
    CHECK(widthWith("true") == "72");
    CHECK(widthWith("false") == "48");
}

TEST_CASE(Settings_ThemeValuesAreReadUnderTheirOwnPrefix) {
    ampify::Settings settings;
    settings.Set("themes.night.radius", "12");
    settings.Set("themes.night.hide-radio", "true");
    settings.Set("themes.nightfall.radius", "4");
    settings.Set("theme.active", "night");
    std::map<std::string, std::string> values = th::ReadThemeValues(settings, "night");
    CHECK(values.size() == 2);
    CHECK(values["radius"] == "12" && values["hide-radio"] == "true");
    CHECK(th::ReadThemeValues(settings, "").empty());
}

// Import writes the file's values into settings.txt and Reset all takes the keys out: both must apply the theme again,
// as a click on the card does, and a reset must give the manifest's default back.
TEST_CASE(Worker_ReloadsAfterAnImportAndAfterAReset) {
    ampify::test::ScratchDir kit("worker-import");
    WriteFile(kit / "themes" / "test" / "manifest.json", kSettingsManifest);
    WriteFile(kit / "themes" / "test" / "user.css", "@setting hide-radio { #Radio { visibility: collapsed; } }\n");

    ampify::Settings settings;
    settings.Set("theme.active", "test");
    th::ThemeWorker worker(kit);
    th::SessionRequest first = worker.Tick(settings, 600);

    std::vector<ampify::SettingSpec> specs = ampify::DeclaredSettings(kSettingsManifest);
    ampify::settings_panel::ImportRefusal refusal;
    std::optional<std::map<std::string, std::string>> imported = ampify::settings_panel::ImportSettings(
        R"({"format": "ampify-settings", "version": 1, "kind": "theme", "id": "test", "values": {"hide-radio": true}})",
        "theme", "test", specs, refusal);
    CHECK(imported.has_value());
    for (const auto& [key, value] : imported.value_or(std::map<std::string, std::string>{})) {
        settings.Set("themes.test." + key, value);
    }
    th::SessionRequest afterImport = worker.Tick(settings, 600);
    CHECK(afterImport.generation == first.generation + 1);
    CHECK(afterImport.theme && OwnRules(*afterImport.theme) == 1);

    settings.Remove("themes.test.hide-radio");
    th::SessionRequest afterReset = worker.Tick(settings, 600);
    CHECK(afterReset.generation == afterImport.generation + 1);
    CHECK(afterReset.theme && OwnRules(*afterReset.theme) == 0);
    std::filesystem::remove_all(kit);
}

#ifdef _WIN32
TEST_CASE(Worker_LoadsAgainAThemeAnotherProgramHeld) {
    ampify::test::ScratchDir kit("worker-held");
    const std::filesystem::path css = kit / "themes" / "test" / "user.css";
    WriteFile(css, "#Radio { visibility: collapsed; }\n");
    ampify::Settings settings;
    settings.Set("theme.active", "test");
    th::ThemeWorker worker(kit);

    std::FILE* held = _wfsopen(css.c_str(), L"rb", _SH_DENYRW);
    CHECK(held != nullptr);
    th::SessionRequest without = worker.Tick(settings, 600);
    CHECK(!without.theme || OwnRules(*without.theme) == 0);
    CHECK(worker.Tick(settings, 600).generation == without.generation);
    if (held) std::fclose(held);

    th::SessionRequest after = worker.Tick(settings, 600);
    CHECK(after.theme && OwnRules(*after.theme) == 1);
    CHECK(worker.Tick(settings, 600).generation == after.generation);

    // Held again once it is on screen: it stays there, and nothing is loaded again for it.
    held = _wfsopen(css.c_str(), L"rb", _SH_DENYRW);
    CHECK(worker.Tick(settings, 600).generation == after.generation);
    CHECK(worker.FilesHeld());
    if (held) std::fclose(held);
    CHECK(worker.Tick(settings, 600).generation == after.generation);
    CHECK(!worker.FilesHeld());
}
#endif

TEST_CASE(Worker_StartsOnTheSchemeTheManifestNames) {
    ampify::test::ScratchDir kit("worker-default");
    WriteFile(kit / "themes" / "midnight" / "colors.ini", "[Base]\nA = FFFFFF\n\n[Dark]\nA = 000000\n");
    WriteFile(kit / "themes" / "midnight" / "manifest.json", R"({"id": "midnight", "defaultScheme": "Dark"})");

    ampify::Settings settings;
    settings.Set("theme.active", "midnight");
    th::ThemeWorker worker(kit);
    th::SessionRequest request = worker.Tick(settings, 600);
    CHECK(request.theme && request.theme->scheme == "Dark");
    CHECK(request.schemeReason == "the theme's default");
    std::filesystem::remove_all(kit);
}

TEST_CASE(Settings_ScheduleIsKeptAndOnlyWrittenWhenSet) {
    ampify::Settings settings;
    th::ThemeSettings value;
    value.schedule = "07:00=Light,19:00=Dark";
    th::WriteThemeSettings(settings, value);
    CHECK(th::ReadThemeSettings(settings).schedule == "07:00=Light,19:00=Dark");
    th::WriteThemeSettings(settings, th::ThemeSettings{});
    CHECK(!settings.Get("theme.schedule").has_value());
}

TEST_CASE(Accent_ParsesSixDigitsWithOrWithoutHash) {
    const th::Argb red{0xFF, 0xFA, 0x2D, 0x48};
    CHECK(th::ParseAccent("FA2D48") == red);
    CHECK(th::ParseAccent("#fa2d48") == red);
    CHECK(!th::ParseAccent(""));
    CHECK(!th::ParseAccent("FA2D4"));
    CHECK(!th::ParseAccent("#F00"));
    CHECK(!th::ParseAccent("#FFFA2D48"));
    CHECK(!th::ParseAccent("GG2D48"));
}

TEST_CASE(Accent_ChosenOneReplacesTheSchemesAndWhatFollowsIt) {
    MemoryFiles files;
    files.files["colors.ini"] =
        "[Base]\nAccentFillColorDefaultBrush = 1ED760\nAccentFillColorSecondaryBrush = 1DB954\n"
        "TextOnAccentFillColorPrimaryBrush = 000000\nTextFillColorPrimaryBrush = FFFFFF\n";
    files.files["user.css"] = ".play-button { background: $AccentFillColorDefaultBrush; }\n";
    th::LoadOptions options;
    options.accent = th::Argb{0xFF, 0xFA, 0x2D, 0x48};
    th::Theme theme = Load(files, options);

    CHECK(ResourceValue(theme, "AccentFillColorDefaultBrush") == "#FFFA2D48");
    CHECK(ResourceValue(theme, "AccentFillColorSecondaryBrush") == "#E6FA2D48");  // derived again: 90%
    CHECK(ResourceValue(theme, "SliderTrackValueFill") == "#FFFA2D48");
    CHECK(ResourceValue(theme, "TextOnAccentFillColorPrimaryBrush") == "ABSENT");   // white reads on this red
    CHECK(ResourceValue(theme, "TextFillColorPrimaryBrush") == "#FFFFFFFF");        // the rest of the scheme stays
    CHECK(Assigned(theme, ".play-button", "Background") == "#FFFA2D48");
    CHECK(Assigned(theme, ".scrubber", "Foreground") == "#FFFA2D48");
    int accents = 0;
    for (const th::ResourceOverride& resource : theme.resources) accents += resource.key == "AccentFillColorDefaultBrush";
    CHECK(accents == 1);

    // Without a choice, the scheme's accent stays.
    CHECK(ResourceValue(Load(files), "AccentFillColorDefaultBrush") == "#FF1ED760");
}

TEST_CASE(Accent_ChosenOneReplacesSpicetifysButton) {
    MemoryFiles files;
    files.files["color.ini"] = "[Night]\nmain = 0B0B10\ntext = F5F5F7\nbutton = FF5C8A\nplayback-bar = FF5C8A\n";
    th::LoadOptions options;
    options.accent = th::Argb{0xFF, 0x0A, 0x84, 0xFF};
    th::Theme theme = Load(files, options);
    CHECK(ResourceValue(theme, "AccentFillColorDefaultBrush") == "#FF0A84FF");
    // Apple's repeat icon, the shuffle dot and the lit sidebar entries read the accent text keys.
    CHECK(ResourceValue(theme, "AccentTextFillColorPrimaryBrush") == "#FF0A84FF");
    CHECK(ResourceValue(theme, "AccentTextFillColorSecondaryBrush") == "#E60A84FF");
    CHECK(Assigned(theme, "ScrubberControl#LCDScrubber", "Foreground") == "#FF0A84FF");
    CHECK(theme.variables["spice-button"] == "#FF0A84FF");
}

TEST_CASE(Accent_WithoutAThemeAppliesTheAccentAlone) {
    th::LoadOptions options;
    options.accent = th::Argb{0xFF, 0xFA, 0x2D, 0x48};
    th::Theme alone = th::LoadAccentOnly(options);
    CHECK(alone.usable && alone.id == th::kAccentOnlyId);
    CHECK(ResourceValue(alone, "AccentFillColorDefaultBrush") == "#FFFA2D48");
    CHECK(ResourceValue(alone, "ToggleSwitchFillOn") == "#FFFA2D48");
    CHECK(ResourceValue(alone, "AccentTextFillColorPrimaryBrush") == "#FFFA2D48");
    CHECK(Assigned(alone, ".scrubber", "Foreground") == "#FFFA2D48");
    CHECK(!alone.dark.has_value());  // Apple Music keeps its own light or dark mode

    ampify::test::ScratchDir kit("worker-accent");
    ampify::Settings settings;
    th::ThemeWorker worker(kit);
    th::SessionRequest none = worker.Tick(settings, 600);
    CHECK(!none.theme && none.themeId.empty());
    settings.Set("theme.accent", "#FA2D48");
    th::SessionRequest chosen = worker.Tick(settings, 600);
    CHECK(chosen.generation == none.generation + 1);
    CHECK(chosen.themeId == th::kAccentOnlyId && chosen.theme && chosen.theme->usable);
    settings.Set("theme.accent", "not a colour");
    CHECK(!worker.Tick(settings, 600).theme);
    std::filesystem::remove_all(kit);
}

TEST_CASE(Worker_StepsAsideUnderAWindowsContrastTheme) {
    ampify::test::ScratchDir kit("worker-contrast");
    WriteFile(kit / "themes" / "midnight" / "colors.ini", "[Dark]\nA = 000000\n");
    WriteFile(kit / "themes" / "midnight" / "user.css", "Page { background: $A; }\n");
    WriteFile(kit / "snippets" / "calm" / "user.css", "Page { opacity: 0.5; }\n");
    WriteFile(kit / "sidebar.json", "{\"items\":[{\"name\":\"Radio\",\"hidden\":true}]}");
    ampify::Settings settings;
    settings.Set("theme.active", "midnight");
    settings.Set("theme.accent", "#FA2D48");
    settings.Set("snippets.calm.enabled", "1");

    th::ThemeWorker worker(kit);
    th::SessionRequest before = worker.Tick(settings, 600);
    CHECK(before.theme && before.snippets.size() == 1);

    worker.SetHighContrast(true);
    th::SessionRequest contrast = worker.Tick(settings, 600);
    CHECK(contrast.generation == before.generation + 1);
    CHECK(!contrast.theme && contrast.themeId.empty());  // the accent waits too
    CHECK(contrast.snippets.empty());
    CHECK(contrast.layout && contrast.layout->assignments.size() == 1);  // the order of the sidebar is no colour

    worker.SetHighContrast(false);
    th::SessionRequest back = worker.Tick(settings, 600);
    CHECK(back.theme && back.themeId == "midnight" && back.snippets.size() == 1);
}

TEST_CASE(Worker_ReloadsOnlyWhenSomethingChanges) {
    ampify::test::ScratchDir kit("worker");
    WriteFile(kit / "themes" / "midnight" / "colors.ini", "[Light]\nA = FFFFFF\n\n[Dark]\nA = 000000\n");
    WriteFile(kit / "themes" / "midnight" / "user.css", "Page { background: $A; }\n");
    WriteFile(kit / "snippets" / "calm" / "user.css", "Page { opacity: 0.5; }\n");

    ampify::Settings settings;
    settings.Set("theme.active", "midnight");
    settings.Set("theme.scheme", "auto");

    th::ThemeWorker worker(kit);
    worker.SetSystemDark(true);
    th::SessionRequest first = worker.Tick(settings, 600);
    CHECK(first.theme && first.theme->scheme == "Dark");
    CHECK(first.schemeReason == "Windows dark mode");
    CHECK(first.snippets.empty());
    CHECK(!first.layout);

    th::SessionRequest same = worker.Tick(settings, 601);
    CHECK(same.generation == first.generation);

    worker.SetSystemDark(false);
    th::SessionRequest light = worker.Tick(settings, 602);
    CHECK(light.generation == first.generation + 1);
    CHECK(light.theme && light.theme->scheme == "Light");

    settings.Set("theme.schedule", "07:00=Light,19:00=Dark");
    CHECK(worker.Tick(settings, 600).generation == light.generation);  // still Light: no reload
    th::SessionRequest evening = worker.Tick(settings, 20 * 60);
    CHECK(evening.generation == light.generation + 1);
    CHECK(evening.theme && evening.theme->scheme == "Dark");
    CHECK(evening.schemeReason == "schedule 19:00");

    settings.Set("snippets.calm.enabled", "1");
    th::SessionRequest withSnippet = worker.Tick(settings, 20 * 60);
    CHECK(withSnippet.generation == evening.generation + 1);
    CHECK(withSnippet.snippets.size() == 1);
    if (withSnippet.snippets.size() == 1) CHECK(withSnippet.snippets[0]->usable);

    WriteFile(kit / "sidebar.json", "{\"items\":[{\"name\":\"Radio\",\"hidden\":true}]}");
    th::SessionRequest withLayout = worker.Tick(settings, 20 * 60);
    CHECK(withLayout.generation == withSnippet.generation + 1);
    CHECK(withLayout.layout && withLayout.layout->assignments.size() == 1);

    settings.Set("theme.inspect", "1");
    th::SessionRequest inspect = worker.Tick(settings, 20 * 60);
    CHECK(inspect.inspect);
    CHECK(inspect.generation == withLayout.generation);  // asking for a dump reloads nothing
}

TEST_CASE(Layout_ParsesWritesAndGenerates) {
    std::vector<std::string> problems;
    std::optional<th::LayoutConfig> config = th::ParseLayout(
        "{\"version\":1,\"reorder\":true,\"items\":[{\"name\":\"Home\"},{\"name\":\"Radio\",\"hidden\":true},"
        "{\"name\":\"bad name\"},{\"name\":\"Home\"},{\"name\":\"Store\",\"hidden\":\"yes\"}]}",
        problems);
    CHECK(config.has_value());
    if (config) {
        CHECK(config->reorder);
        CHECK(config->items.size() == 3);
        CHECK(config->items[1].hidden);
        std::vector<std::string> again;
        std::optional<th::LayoutConfig> back = th::ParseLayout(th::WriteLayout(*config), again);
        CHECK(back && back->items.size() == 3 && back->items[1].name == "Radio" && back->items[1].hidden && again.empty());
    }
    CHECK(problems.size() == 3);
    CHECK(!th::ParseLayout("[1]", problems).has_value());
    CHECK(!th::ParseLayout("{\"version\":1}", problems).has_value());

    ListTree tree({"Home", "Browse", "Radio"});
    std::vector<std::string> names = th::NamesMatching(tree.Snapshot(), Sel("NavigationViewItem"));
    CHECK((names == std::vector<std::string>{"Home", "Browse", "Radio"}));

    th::LayoutConfig fresh = th::GenerateLayout(std::nullopt, names);
    CHECK(fresh.reorder && fresh.items.size() == 3 && !fresh.items[0].hidden);

    th::LayoutConfig existing;
    existing.items = {{"Radio", true}, {"Closed", false}};
    th::LayoutConfig merged = th::GenerateLayout(existing, names);
    CHECK(!merged.reorder);  // an existing file keeps its choice
    CHECK(merged.items.size() == 4);
    if (merged.items.size() == 4) {
        CHECK(merged.items[0].name == "Radio" && merged.items[0].hidden);
        CHECK(merged.items[1].name == "Closed");  // kept: its page may simply be closed
        CHECK(merged.items[2].name == "Home");
    }
}

TEST_CASE(Session_SidebarJsonHidesAndReordersThenRestores) {
    std::vector<std::string> problems;
    std::optional<th::LayoutConfig> config = th::ParseLayout(
        "{\"reorder\":true,\"items\":[{\"name\":\"Radio\"},{\"name\":\"Home\"},{\"name\":\"Browse\",\"hidden\":true}]}",
        problems);
    CHECK(config.has_value());
    auto layout = std::make_shared<th::Theme>();
    layout->usable = true;
    if (config) th::AddLayoutRules(*config, th::LayoutKind::Sidebar, *layout);
    CHECK(layout->assignments.size() == 4);
    if (!layout->assignments.empty()) {
        CHECK(layout->assignments[0].selector.text == "NavigationViewItem#Radio");
        CHECK(layout->assignments[0].source == "sidebar.json");
    }

    ListTree tree({"Home", "Browse", "Radio"});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeSession session(journal);
    th::SessionRequest request;
    request.layout = layout;
    request.generation = 1;
    session.Tick(tree, request);
    CHECK((tree.Names() == std::vector<std::string>{"Radio", "Home", "Browse"}));
    CHECK(tree.items[2].visibility.text == "Collapsed");
    CHECK(log.str().find("(sidebar.json line 3)") != std::string::npos);

    th::SessionRequest none;
    none.generation = 2;
    session.Tick(tree, none);
    CHECK((tree.Names() == std::vector<std::string>{"Home", "Browse", "Radio"}));
    CHECK(tree.items[1].visibility.text == "Visible");

    th::Theme home;
    th::LayoutConfig sections;
    sections.items = {{"NewReleases", true}};
    th::AddLayoutRules(sections, th::LayoutKind::Home, home);
    CHECK(home.assignments.size() == 1);  // no reorder: only the hiding
    if (!home.assignments.empty()) CHECK(home.assignments[0].selector.text == "#NewReleases");
}

TEST_CASE(Inspector_ExportsTheTreeAsJson) {
    FakeTree tree = MakePage();
    tree.resources["AccentFillColorDefaultBrush"] = Brush("#FF0A84FF");
    tree.elements[0].properties["FlowDirection"] = {th::ValueKind::Keyword, "LeftToRight"};

    std::string text = th::InspectTreeJson(tree);
    std::string error;
    std::optional<ampify::Json> json = ampify::Json::Parse(text, &error);
    CHECK(json.has_value());
    if (!json) {
        ampify::test::ReportFailure(__FILE__, __LINE__, "inspector.json: " + error);
        return;
    }
    CHECK(!*json->Find("truncated")->AsBool());
    const ampify::Json::Array& resources = *json->Find("resources")->AsArray();
    CHECK(resources.size() == 1 && *resources[0].Find("key")->AsString() == "AccentFillColorDefaultBrush");
    const ampify::Json::Array& nodes = *json->Find("nodes")->AsArray();
    CHECK(nodes.size() == 5);
    if (nodes.size() == 5) {
        CHECK(*nodes[0].Find("parent")->AsNumber() == -1);
        CHECK(*nodes[0].Find("properties")->Find("FlowDirection")->AsString() == "LeftToRight");
        CHECK(*nodes[2].Find("selector")->AsString() == "Grid#Bar > TextBlock");
        CHECK(*nodes[2].Find("parent")->AsNumber() == 1);
        CHECK(*nodes[1].Find("name")->AsString() == "Bar");
        CHECK(*nodes[1].Find("properties")->Find("Background")->AsString() == "#FF0000FF");
    }

    th::InspectOptions small;
    small.maxLines = 2;
    std::optional<ampify::Json> cut = ampify::Json::Parse(th::InspectTreeJson(tree, small));
    CHECK(cut && *cut->Find("truncated")->AsBool() && cut->Find("nodes")->AsArray()->size() == 2);
}

TEST_CASE(Examples_AllThemesAndSnippetsLoadWithoutProblems) {
    const std::filesystem::path source(AMPIFY_SOURCE_DIR);
    std::vector<std::string> themes = th::ListThemeFolders(source / "themes");
    CHECK(themes.size() >= 8);
    std::shared_ptr<const th::Theme> base;
    for (const std::string& name : themes) {
        std::filesystem::path folder = source / "themes" / name;
        th::FolderFiles files(folder);
        th::Theme theme = th::LoadTheme(name, folder.generic_string(), files);
        CHECK(theme.usable);
        CHECK(!theme.assignments.empty() || !theme.resources.empty());
        for (const std::string& problem : theme.problems) {
            ampify::test::ReportFailure(__FILE__, __LINE__, name + " : " + problem);
        }
        if (name == "palettes") base = Shared(std::move(theme));
    }

    std::vector<std::string> snippets = th::ListSnippetFolders(source / "themes" / "snippets");
    CHECK(!snippets.empty());
    for (const std::string& name : snippets) {
        std::filesystem::path folder = source / "themes" / "snippets" / name;
        th::FolderFiles files(folder);
        // A snippet must work over a theme and without one.
        for (const th::Theme* over : {base.get(), static_cast<const th::Theme*>(nullptr)}) {
            th::Theme snippet = th::LoadSnippet(name, folder.generic_string(), files, over);
            CHECK(snippet.usable);
            CHECK(!snippet.assignments.empty() || !snippet.resourceDictionary.empty());
            for (const std::string& problem : snippet.problems) {
                ampify::test::ReportFailure(__FILE__, __LINE__, "snippet " + name + " : " + problem);
            }
        }

        std::optional<std::string> manifest = files.Read("manifest.json");
        CHECK(manifest.has_value());
        ampify::ManifestResult result =
            ampify::ParseManifest(manifest.value_or(""), name, 1, [&](const std::string& file) { return files.Exists(file); });
        CHECK(result.manifest.has_value() && result.manifest->kind == ampify::ElementKind::Snippet);
        for (const std::string& error : result.errors) {
            ampify::test::ReportFailure(__FILE__, __LINE__, "snippet " + name + " manifest: " + error);
        }
    }
}

// CSS draws a gradient's lines square to its angle on the element as it is, and the line from corner to corner; the
// converted points assume a square. A tall narrow column at 135deg kept its top right and bottom left corners at the
// middle of the line, where Glass's rim is dark, and its outline looked unfinished there.
TEST_CASE(Properties_GradientFitsTheElementsShape) {
    auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    auto at = [](const th::GradientLine& line, double u, double v) {  // the position of a point of the element, 0 to 1
        const double x = line.x2 - line.x1, y = line.y2 - line.y1;
        return ((u - line.x1) * x + (v - line.y1) * y) / (x * x + y * y);
    };
    const th::GradientLine diagonal{0, 0, 1, 1};
    th::GradientLine square = th::FitGradient(diagonal, 300, 300);
    CHECK(near(square.x1, 0) && near(square.y1, 0) && near(square.x2, 1) && near(square.y2, 1));

    // 48 wide, 800 high: every corner keeps the position CSS gives it, (x + y) / (48 + 800) along the line.
    th::GradientLine column = th::FitGradient(diagonal, 48, 800);
    CHECK(near(at(column, 0, 0), 0));
    CHECK(near(at(column, 1, 0), 48.0 / 848));
    CHECK(near(at(column, 0, 1), 800.0 / 848));
    CHECK(near(at(column, 1, 1), 1));

    // Along an axis the shape changes nothing; an element not laid out yet keeps the square's points.
    th::GradientLine down = th::FitGradient({0.5, 0, 0.5, 1}, 48, 800);
    CHECK(near(down.x1, 0.5) && near(down.y1, 0) && near(down.x2, 0.5) && near(down.y2, 1));
    th::GradientLine unsized = th::FitGradient(diagonal, 0, 800);
    CHECK(near(unsized.x2, 1) && near(unsized.y2, 1));
}

TEST_CASE(Properties_GradientsImagesAndAcrylic) {
    th::Palette palette;
    palette.Define("Accent", th::Argb{0xFF, 0xFA, 0x2D, 0x48});
    MemoryFiles files;
    files.files["images/bg.png"] = "PNG";

    // The points are relative to the element; the line reaches the corners, as CSS draws it.
    CHECK(Converted("background", "linear-gradient(90deg, #000000, #FFFFFF)", palette, files) ==
          "0,0.5,1,0.5;#FF000000@0;#FFFFFFFF@1");
    CHECK(Converted("background", "linear-gradient(to bottom, #000 0%, $accent 50%, #FFF)", palette, files) ==
          "0.5,0,0.5,1;#FF000000@0;#FFFA2D48@0.5;#FFFFFFFF@1");
    CHECK(Converted("background", "linear-gradient(135deg, #000, #111, #222, #333)", palette, files) ==
          "0,0,1,1;#FF000000@0;#FF111111@0.3333;#FF222222@0.6667;#FF333333@1");
    CHECK(Converted("background", "linear-gradient(#000, transparent)", palette, files) ==
          "0.5,0,0.5,1;#FF000000@0;#00FFFFFF@1");
    CHECK(Converted("color", "linear-gradient(to top right, #000, #FFF)", palette, files) ==
          "0,1,1,0;#FF000000@0;#FFFFFFFF@1");
    CHECK(Converted("background", "linear-gradient(45deg, #000 60%, #FFF 20%)", palette, files).ends_with("@0.6;#FFFFFFFF@0.6"));
    CHECK(Converted("background", "linear-gradient(90deg, #000)", palette, files).find("two colors") != std::string::npos);
    CHECK(Converted("background", "linear-gradient(1turn, #000, #FFF)", palette, files).find("angle") != std::string::npos);
    CHECK(Converted("background", "linear-gradient(#000 150%, #FFF)", palette, files).find("position") != std::string::npos);
    CHECK(Converted("background", "linear-gradient(#000, $Missing)", palette, files).find("is not in [colors]") != std::string::npos);
    CHECK(Converted("background", "linear-gradient(to middle, #000, #FFF)", palette, files).rfind("PROBLEM", 0) == 0);

    CHECK(Converted("background", "url(images/bg.png) cover", palette, files) == "C:/themes/test/images/bg.png|UniformToFill");
    CHECK(Converted("background", "url(images/bg.png) contain", palette, files) == "C:/themes/test/images/bg.png|Uniform");
    CHECK(Converted("background", "url('images/bg.png') FILL", palette, files) == "C:/themes/test/images/bg.png|Fill");
    CHECK(Converted("background", "url(images/bg.png) tile", palette, files).find("image fit") != std::string::npos);
    CHECK(Converted("background", "url(../bg.png) cover", palette, files).find("not allowed") != std::string::npos);

    CHECK(th::FindProperty("backdrop")->xaml == "Background");
    CHECK(Converted("backdrop", "acrylic(#1C1C1E, 0.6)", palette, files) == "#FF1C1C1E;0.6");
    CHECK(Converted("backdrop", "acrylic($accent, 1)", palette, files) == "#FFFA2D48;1");
    CHECK(Converted("backdrop", "acrylic(#1C1C1E, 1.5)", palette, files).find("outside 0 to 1") != std::string::npos);
    CHECK(Converted("backdrop", "acrylic(#1C1C1E)", palette, files).find("two values") != std::string::npos);
    // liquid-glass: Ampify's glass, its blur and saturation optional (12 px, 1.8 times more vivid).
    CHECK(Converted("backdrop", "liquid-glass(#1C1C1E, 0.3)", palette, files) == "#FF1C1C1E;0.3;glass,12,1.8");
    CHECK(Converted("backdrop", "Liquid-Glass($accent, 0.2, 20px, 1.2)", palette, files) == "#FFFA2D48;0.2;glass,20,1.2");
    CHECK(Converted("backdrop", "liquid-glass(#fff, 0.2, 50px)", palette, files).find("0 to 40") != std::string::npos);
    CHECK(Converted("backdrop", "liquid-glass(#fff, 0.2, 8px, 9)", palette, files).find("0 to 4") != std::string::npos);
    CHECK(Converted("backdrop", "liquid-glass(#fff)", palette, files).find("two to five") != std::string::npos);
    // The element's corner radius, for the light along its outline.
    CHECK(Converted("backdrop", "liquid-glass(#1C1C1E, 0.3, 12px, 1.8, 20)", palette, files) == "#FF1C1C1E;0.3;glass,12,1.8,20");
    CHECK(Converted("backdrop", "liquid-glass(#fff, 0.2, 8px, 1, 200)", palette, files).find("0 to 100") != std::string::npos);
    CHECK(Converted("backdrop", "#1C1C1E", palette, files).find("acrylic(") != std::string::npos);
}

TEST_CASE(Properties_LayoutTransformsShadowsAndFonts) {
    th::Palette palette;
    MemoryFiles files;
    files.files["fonts/Inter.ttf"] = "TTF";
    files.files["fonts/Inter.woff"] = "WOFF";

    CHECK(Converted("horizontal-alignment", "center", palette, files) == "Center");
    CHECK(Converted("horizontal-alignment", "Right", palette, files) == "Right");
    CHECK(Converted("vertical-alignment", "bottom", palette, files) == "Bottom");
    CHECK(Converted("vertical-alignment", "stretch", palette, files) == "Stretch");
    CHECK(Converted("vertical-alignment", "left", palette, files).find("top, center, bottom") != std::string::npos);

    CHECK(th::FindProperty("grid-row")->xaml == "Grid.Row");
    CHECK(th::FindProperty("z-index")->xaml == "Canvas.ZIndex");
    CHECK(Converted("grid-row", "2", palette, files) == "2");
    CHECK(Converted("grid-column", "0", palette, files) == "0");
    CHECK(Converted("grid-row", "-1", palette, files).find("starts at 0") != std::string::npos);
    CHECK(Converted("grid-column-span", "0", palette, files).find("starts at 1") != std::string::npos);
    CHECK(Converted("grid-row-span", "3", palette, files) == "3");
    CHECK(Converted("z-index", "-5", palette, files) == "-5");
    CHECK(Converted("z-index", "1.5", palette, files).find("whole number") != std::string::npos);

    // CompositeTransform: scaleX, scaleY, rotation, translateX, translateY.
    CHECK(Converted("transform", "scale(1.05)", palette, files) == "1.05,1.05,0,0,0");
    CHECK(Converted("transform", "scale(2, 3) rotate(-5deg) translate(10px, 4)", palette, files) == "2,3,-5,10,4");
    CHECK(Converted("transform", "translateY(8px) scaleX(2)", palette, files) == "2,1,0,0,8");
    CHECK(Converted("transform", "rotate(10deg) rotate(5deg)", palette, files) == "1,1,15,0,0");
    CHECK(Converted("transform", "none", palette, files) == "1,1,0,0,0");
    CHECK(Converted("transform", "skew(4deg)", palette, files).find("unknown") != std::string::npos);
    CHECK(Converted("transform", "rotate(5)", palette, files).find("degrees") != std::string::npos);
    CHECK(Converted("transform", "scale(1.05", palette, files).rfind("PROBLEM", 0) == 0);

    CHECK(Converted("transform-origin", "50% 50%", palette, files) == "0.5,0.5");
    CHECK(Converted("transform-origin", "center", palette, files) == "0.5,0.5");
    CHECK(Converted("transform-origin", "top left", palette, files) == "0,0");
    CHECK(Converted("transform-origin", "right", palette, files) == "1,0.5");
    CHECK(Converted("transform-origin", "bottom", palette, files) == "0.5,1");
    CHECK(Converted("transform-origin", "25% 100%", palette, files) == "0.25,1");
    CHECK(Converted("transform-origin", "10px 5px", palette, files).find("origin") != std::string::npos);
    CHECK(Converted("transform-origin", "left right", palette, files).rfind("PROBLEM", 0) == 0);

    // transition: the animated properties and their duration in milliseconds, transform first, then opacity, then
    // background; the easing words are accepted and ignored.
    CHECK(Converted("transition", "transform 200ms", palette, files) == "transform:200");
    CHECK(Converted("transition", "opacity .15s ease, background 300ms", palette, files) == "opacity:150;background:300");
    CHECK(Converted("transition", "all 250ms ease-out", palette, files) ==
          "transform:250;opacity:250;background:250;filter:250");
    CHECK(Converted("transition", "background 0.2s, transform 120ms linear", palette, files) ==
          "transform:120;background:200");
    CHECK(Converted("transition", "none", palette, files).empty());
    CHECK(Converted("transition", "color 200ms", palette, files).find("transform, opacity, background") !=
          std::string::npos);
    CHECK(Converted("transition", "transform", palette, files).find("duration") != std::string::npos);
    CHECK(Converted("transition", "opacity 9s", palette, files).find("5 s") != std::string::npos);
    CHECK(Converted("transition", "filter 300ms", palette, files) == "filter:300");
    // width glides Apple's own widths frame by frame: only when named, never through `all`.
    CHECK(Converted("transition", "width 1s linear", palette, files) == "width:1000");
    CHECK(Converted("transition", "opacity 150ms, width 800ms", palette, files) == "opacity:150;width:800");
    CHECK(Converted("transition", "all 200ms", palette, files).find("width") == std::string::npos);

    // filter: a blur in pixels (the standard deviation, as in CSS), 0 for none; other filters are not available.
    CHECK(Converted("filter", "blur(4px)", palette, files) == "4");
    CHECK(Converted("filter", "blur(2.5)", palette, files) == "2.5");
    CHECK(Converted("filter", "none", palette, files) == "0");
    CHECK(Converted("filter", "blur(0)", palette, files) == "0");
    CHECK(Converted("filter", "blur(35px)", palette, files) == "35");
    CHECK(Converted("filter", "blur(36px)", palette, files).find("0 to 35") != std::string::npos);
    // edges(): only towards the top and bottom, over that share of the height each, or top then bottom.
    CHECK(Converted("filter", "blur(10px) edges(30%)", palette, files) == "10,0.3,0.3");
    CHECK(Converted("filter", "Blur(8PX)  Edges( 50% )", palette, files) == "8,0.5,0.5");
    CHECK(Converted("filter", "blur(8px) edges(0% 45%)", palette, files) == "8,0,0.45");
    CHECK(Converted("filter", "blur(8px) edges(0% 0%)", palette, files).find("edges") != std::string::npos);
    CHECK(Converted("filter", "blur(8px) edges(10% 20% 30%)", palette, files).find("edges") != std::string::npos);
    CHECK(Converted("filter", "blur(10px) edges(60%)", palette, files).find("at most 50%") != std::string::npos);
    CHECK(Converted("filter", "blur(10px) edges(0%)", palette, files).find("edges") != std::string::npos);
    CHECK(Converted("filter", "blur(10px) edges(30px)", palette, files).find("edges") != std::string::npos);
    CHECK(Converted("filter", "edges(30%)", palette, files).find("after blur()") != std::string::npos);
    CHECK(Converted("filter", "blur(2px) blur(4px)", palette, files).find("unreadable") != std::string::npos);
    CHECK(Converted("filter", "drop-shadow(2px)", palette, files).find("unreadable") != std::string::npos);
    // Colour filters fold into one matrix after the amount and the edges ("0,0" without edges).
    const std::string gray = Converted("filter", "grayscale(1)", palette, files);
    CHECK(gray.starts_with("0,0,0,0.2126,0.2126,0.2126,0,"));
    CHECK(Converted("filter", "grayscale(100%)", palette, files) == gray);
    CHECK(Converted("filter", "saturate(0)", palette, files) == gray);
    CHECK(Converted("filter", "blur(6px) grayscale(1)", palette, files) == "6" + gray.substr(1));
    CHECK(Converted("filter", "blur(6px) edges(20%) sepia(1)", palette, files).starts_with("6,0.2,0.2,0.393,"));
    // A filter that changes nothing writes no matrix.
    CHECK(Converted("filter", "saturate(1) brightness(100%)", palette, files) == "0");
    CHECK(Converted("filter", "blur(3px) hue-rotate(0deg)", palette, files) == "3");
    CHECK(Converted("filter", "saturate(-1)", palette, files).find("unreadable saturate") != std::string::npos);
    CHECK(Converted("filter", "contrast(20)", palette, files).find("unreadable contrast") != std::string::npos);
    CHECK(Converted("filter", "hue-rotate(90)", palette, files).find("unreadable hue-rotate") != std::string::npos);
    // tint and duotone take the theme's colours; not Apple's own (read when written, after the matrix is built).
    CHECK(Converted("filter", "tint(#ff0000)", palette, files).starts_with("0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,"));
    CHECK(Converted("filter", "tint($accent, 0.5)", palette, files).find(",") != std::string::npos);
    CHECK(Converted("filter", "tint(#ff0000, 2)", palette, files).find("unreadable tint") != std::string::npos);
    CHECK(Converted("filter", "duotone(#000, #fff)", palette, files) == gray);
    CHECK(Converted("filter", "duotone(#102030)", palette, files).find("unreadable duotone") != std::string::npos);

    CHECK(Converted("box-shadow", "16px", palette, files) == "16");
    CHECK(Converted("box-shadow", "none", palette, files) == "0");
    CHECK(Converted("box-shadow", "200", palette, files).find("0 to 100") != std::string::npos);
    CHECK(Converted("box-shadow", "0 4px 8px #000", palette, files).find("depth") != std::string::npos);

    // overflow and clip-path: a rectangle inset from the element's edges, left, top, right, bottom; empty for none.
    CHECK(Converted("overflow", "hidden", palette, files) == "0,0,0,0");
    CHECK(Converted("overflow", "clip", palette, files) == "0,0,0,0");
    CHECK(Converted("overflow", "visible", palette, files).empty());
    CHECK(Converted("overflow", "auto", palette, files).find("hidden, clip or visible") != std::string::npos);
    CHECK(Converted("clip-path", "inset(10px)", palette, files) == "10,10,10,10");
    CHECK(Converted("clip-path", "inset(0 20px 4px)", palette, files) == "20,0,20,4");
    CHECK(Converted("clip-path", "inset(1 2 3 4)", palette, files) == "4,1,2,3");
    CHECK(Converted("clip-path", "inset(-8px 0)", palette, files) == "0,-8,0,-8");  // a clip may reach past the edges
    CHECK(Converted("clip-path", "none", palette, files).empty());
    CHECK(Converted("clip-path", "inset(8px round 4px)", palette, files).find("corner-radius") != std::string::npos);
    CHECK(Converted("clip-path", "circle(50%)", palette, files).find("inset(") != std::string::npos);
    CHECK(Converted("clip-path", "inset(10%)", palette, files).rfind("PROBLEM", 0) == 0);

    // Four corners, in CSS order (top-left, top-right, bottom-right, bottom-left), kept as bottom-left first.
    CHECK(Converted("corner-radius", "8 8 0 0", palette, files) == "0,8,8,0");

    CHECK(Converted("font-family", "url(fonts/Inter.ttf#Inter Display)", palette, files) ==
          "file:///C:/themes/test/fonts/Inter.ttf#Inter Display");
    CHECK(Converted("font-family", "url(\"fonts/Inter.ttf#Inter\")", palette, files) ==
          "file:///C:/themes/test/fonts/Inter.ttf#Inter");
    CHECK(Converted("font-family", "url(fonts/Inter.ttf)", palette, files).find("family name") != std::string::npos);
    CHECK(Converted("font-family", "url(fonts/Inter.woff#Inter)", palette, files).find("ttf, otf or ttc") != std::string::npos);
    CHECK(Converted("font-family", "url(../Inter.ttf#Inter)", palette, files).find("not allowed") != std::string::npos);
    CHECK(Converted("font-family", "url(fonts/Absent.otf#Absent)", palette, files).find("not found") != std::string::npos);

    th::ValueContext noAssets{palette, files, "C:/themes/test", false};
    th::Conversion refused = th::ConvertValue(*th::FindProperty("font-family"), "url(fonts/Inter.ttf#Inter)", noAssets);
    CHECK(!refused.value && refused.problem.find("fonts are turned off") != std::string::npos);

    // A font role can point at a font of the theme too.
    files.files["user.css"] = ":root { --font-title: url(fonts/Inter.ttf#Inter); }\nTextBlock { font-role: title; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());
    CHECK(theme.fonts["title"].family == "file:///C:/themes/test/fonts/Inter.ttf#Inter");
}

TEST_CASE(Css_HoverOnTheLastPartOnly) {
    std::string problem;
    std::optional<th::Selector> hover = th::ParseSelector("Grid#TransportBar Button:hover", &problem);
    CHECK(hover.has_value());
    if (!hover) return;
    CHECK(hover->trigger == th::Trigger::Hover);
    CHECK(hover->parts.size() == 2);
    CHECK(hover->parts[1].type == "Button");
    CHECK(hover->text == "Grid#TransportBar Button:hover");
    std::optional<th::Selector> named = th::ParseSelector("#Play:HOVER", &problem);
    CHECK(named.has_value() && named->trigger == th::Trigger::Hover && named->parts[0].name == "Play");
    CHECK(th::ParseSelector("Button", &problem)->trigger == th::Trigger::Always);
    // Matching is structural: the state is the backend's business.
    CHECK(th::SpecificityOf(*hover) == th::SpecificityOf(Sel("Grid#TransportBar Button")));

    MemoryFiles files;
    files.files["user.css"] = "Button, Button:hover { order: 1; opacity: 0.5; }\n";
    th::Theme theme = Load(files);
    CHECK(!ProblemContaining(theme, "not possible under :hover").empty());
    CHECK(OwnRules(theme) == 3);  // order and opacity for Button, opacity only for Button:hover
}

TEST_CASE(Css_ActiveAndFocusGoOnAnyPart) {
    std::string problem;
    std::optional<th::Selector> active = th::ParseSelector("Grid#TransportBar Button:active", &problem);
    CHECK(active.has_value() && active->trigger == th::Trigger::Active && active->parts.size() == 2);
    CHECK(active.has_value() && active->statePart == 1);
    std::optional<th::Selector> focus = th::ParseSelector("AutoSuggestBox:focus", &problem);
    CHECK(focus.has_value() && focus->trigger == th::Trigger::Focus);
    std::optional<th::Selector> within = th::ParseSelector("AutoSuggestBox:FOCUS-WITHIN", &problem);
    CHECK(within.has_value() && within->trigger == th::Trigger::Focus);
    std::optional<th::Selector> counted = th::ParseSelector("Button:active:nth-child(2)", &problem);
    CHECK(counted.has_value() && counted->trigger == th::Trigger::Active && counted->parts[0].nth == 2);
    std::optional<th::Selector> pressedRow = th::ParseSelector("Button:active > Grid", &problem);
    CHECK(pressedRow.has_value() && pressedRow->trigger == th::Trigger::Active && pressedRow->statePart == 0);
    // A structural pseudo-class after the state stays on the same part.
    std::optional<th::Selector> first = th::ParseSelector("Button:hover:first-child Grid", &problem);
    CHECK(first.has_value() && first->statePart == 0 && first->parts[0].nth == 1);
    std::optional<th::Selector> focused = th::ParseSelector("Button:focus:nth-child(2) > Grid", &problem);
    CHECK(focused.has_value() && focused->trigger == th::Trigger::Focus && focused->statePart == 0);
    CHECK(!th::ParseSelector("Button:hover Grid:active", &problem));
    CHECK(problem.find("only one of") != std::string::npos);
    CHECK(!th::ParseSelector("Button:hover:active", &problem));
    CHECK(problem.find("only one of") != std::string::npos);

    th::Stylesheet sheet = th::ParseThemeStylesheet(".play-button:active { opacity: 0.5 }\n");
    CHECK(sheet.rules.size() == 1 && sheet.rules[0].selectors.size() == 1);
    if (sheet.rules.size() == 1 && !sheet.rules[0].selectors.empty()) {
        CHECK(sheet.rules[0].selectors[0].trigger == th::Trigger::Active);
        CHECK(sheet.rules[0].selectors[0].parts.back().type == "AppBarButton");
    }

    MemoryFiles files;
    files.files["user.css"] = "Button:active { order: 1; opacity: 0.5; }\n";
    th::Theme theme = Load(files);
    CHECK(!ProblemContaining(theme, "not possible under :active").empty());
}

namespace {

// Page > Button, with what a real button would have.
FakeTree MakeButtonPage() {
    FakeTree tree;
    tree.Add(-1, "Page", "", {{"Background", Brush("#FF000000")}});
    tree.Add(0, "Button", "Play",
             {{"Background", Brush("#FF000000")},
              {"Opacity", {th::ValueKind::Number, "1"}},
              {"RenderTransform", {th::ValueKind::Opaque, "handle:1"}},
              {"Shadow", {th::ValueKind::Opaque, "handle:2"}}});
    return tree;
}

}  // namespace

TEST_CASE(Engine_OverflowClipsTheElementAndRestoresItsOwnClip) {
    MemoryFiles files;
    files.files["user.css"] =
        "#Play { overflow: hidden; }\n"
        "#Play:hover { clip-path: inset(0 4px); }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree = MakeButtonPage();
    tree.Add(0, "Grid", "Art", {{"Clip", {th::ValueKind::Opaque, "handle:3"}}});
    tree.elements[1].properties["Clip"] = {th::ValueKind::Opaque, "handle:4"};
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(tree.Shown(2, "Clip") == (th::Value{th::ValueKind::Clip, "0,0,0,0"}));
    CHECK(tree.Shown(3, "Clip").text == "handle:3");  // not named by the rule
    tree.PointerEnter(2);
    CHECK(tree.Shown(2, "Clip").text == "4,0,4,0");
    tree.PointerExit(2);
    CHECK(tree.Shown(2, "Clip").text == "0,0,0,0");

    engine.Restore(tree);
    CHECK(tree.Shown(2, "Clip").text == "handle:4");
}

TEST_CASE(Engine_HoverShowsUnderThePointerAndRestores) {
    MemoryFiles files;
    files.files["user.css"] =
        "Button { background: #FF111111; }\n"
        "Button:hover { background: #FF222222; transform: scale(1.05); box-shadow: 16px; }\n"
        "#Play:hover { opacity: 0.5; }\n"
        "Button:hover { font-size: 20; }\n";  // a Button of this tree has no FontSize: refused
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree = MakeButtonPage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK(first.applied == 1 + 4);  // the background, then the four hover values
    CHECK(first.refused == 1);
    CHECK(engine.OriginalCount() == 2);  // the background, and one hover to take off
    CHECK(tree.handlersAttached == 1);
    CHECK(tree.Shown(2, "Background").text == "#FF111111");
    CHECK(tree.Shown(2, "RenderTransform").text == "handle:1");
    CHECK(log.str().find("Hover: Button#Play") != std::string::npos);

    tree.PointerEnter(2);
    CHECK(tree.Shown(2, "Background").text == "#FF222222");
    CHECK(tree.Shown(2, "RenderTransform").text == "1.05,1.05,0,0,0");
    CHECK(tree.Shown(2, "Shadow").text == "16");
    CHECK(tree.Shown(2, "Opacity").text == "0.5");

    // The next tick, under the pointer: the engine sees its own values and leaves the hover alone.
    th::ThemeEngine::Report second = engine.Apply(theme, tree);
    CHECK(second.applied == 0);
    CHECK(tree.handlersAttached == 1);
    CHECK(tree.Shown(2, "Background").text == "#FF222222");

    tree.PointerExit(2);
    CHECK(tree.Shown(2, "Background").text == "#FF111111");
    CHECK(tree.Shown(2, "RenderTransform").text == "handle:1");
    CHECK(tree.Shown(2, "Shadow").text == "handle:2");
    CHECK(tree.Shown(2, "Opacity").text == "1");

    // Taking the theme off under the pointer brings back the originals and removes the handlers.
    tree.PointerEnter(2);
    engine.Restore(tree);
    CHECK(engine.OriginalCount() == 0);
    CHECK(tree.handlersRemoved == 1);
    CHECK(tree.followed.empty());
    CHECK(tree.Shown(2, "Background").text == "#FF000000");
    CHECK(tree.Shown(2, "RenderTransform").text == "handle:1");
    CHECK(tree.Shown(2, "Opacity").text == "1");
    tree.PointerEnter(2);  // nothing follows the pointer any more
    CHECK(tree.Shown(2, "Opacity").text == "1");
}

TEST_CASE(Engine_ActiveAndFocusShowInTheirStates) {
    MemoryFiles files;
    files.files["user.css"] =
        "Button:hover { opacity: 0.8; }\n"
        "Button:active { transform: scale(0.95); opacity: 0.6; }\n"
        "#Play:focus { box-shadow: 16px; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree = MakeButtonPage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK(first.applied == 4);
    CHECK(first.refused == 0);
    CHECK(tree.handlersAttached == 1);
    CHECK(log.str().find("Opacity = 0.6 (:active)") != std::string::npos);

    tree.PointerEnter(2);
    CHECK(tree.Shown(2, "Opacity").text == "0.8");
    tree.Press(2, true);
    CHECK(tree.Shown(2, "Opacity").text == "0.6");  // pressed beats the hover
    CHECK(tree.Shown(2, "RenderTransform").text == "0.95,0.95,0,0,0");
    tree.Press(2, false);
    CHECK(tree.Shown(2, "Opacity").text == "0.8");
    CHECK(tree.Shown(2, "RenderTransform").text == "handle:1");

    tree.Focus(2, true);
    CHECK(tree.Shown(2, "Shadow").text == "16");
    tree.PointerExit(2);
    CHECK(tree.Shown(2, "Opacity").text == "1");
    CHECK(tree.Shown(2, "Shadow").text == "16");  // the focus stays when the pointer leaves
    tree.Focus(2, false);
    CHECK(tree.Shown(2, "Shadow").text == "handle:2");
}

TEST_CASE(Hover_PressAndFocusShowOverTheHoverInOrder) {
    struct Element final : th::HoverTracker::Access {
        std::map<std::string, th::Value, std::less<>> values{{"Background", Brush("#FF111111")}};
        std::optional<th::Value> ReadRaw(th::NodeId, std::string_view property) override {
            auto it = values.find(property);
            if (it == values.end()) return std::nullopt;
            return it->second;
        }
        bool WriteRaw(th::NodeId, std::string_view property, const th::Value& value) override {
            values[std::string(property)] = value;
            writes++;
            return true;
        }
        int writes = 0;
    } element;
    th::HoverTracker states;
    states.Set(7,
               {{"Background", Brush("#FF222222")},
                {"Background", Brush("#FF333333"), th::Trigger::Focus},
                {"Background", Brush("#FF444444"), th::Trigger::Active}},
               element);
    CHECK(states.Uses(7, th::Trigger::Hover) && states.Uses(7, th::Trigger::Focus) && states.Uses(7, th::Trigger::Active));
    CHECK(!states.Uses(8, th::Trigger::Hover));

    states.Enter(7, element);
    CHECK(element.values["Background"] == Brush("#FF222222"));
    states.Toggle(7, th::Trigger::Focus, true, element);
    CHECK(element.values["Background"] == Brush("#FF333333"));  // the focus beats the hover
    states.Toggle(7, th::Trigger::Active, true, element);
    CHECK(element.values["Background"] == Brush("#FF444444"));  // pressed beats both
    int writes = element.writes;
    states.Toggle(7, th::Trigger::Active, true, element);
    CHECK(element.writes == writes);  // already pressed: nothing written

    // The engine writes underneath while the element is pressed, and reads back what it wrote.
    CHECK(states.Write(7, "Background", Brush("#FF555555"), element));
    CHECK(states.Read(7, "Background", element) == Brush("#FF555555"));
    CHECK(element.values["Background"] == Brush("#FF444444"));

    states.Toggle(7, th::Trigger::Active, false, element);
    CHECK(element.values["Background"] == Brush("#FF333333"));
    states.Exit(7, element);
    CHECK(element.values["Background"] == Brush("#FF333333"));  // still focused
    states.Toggle(7, th::Trigger::Focus, false, element);
    CHECK(element.values["Background"] == Brush("#FF555555"));
    CHECK(states.ValueOf(7, "Background", th::Trigger::Active) == Brush("#FF444444"));
    CHECK(states.ValueOf(7, "Background") == Brush("#FF222222"));
}

TEST_CASE(Css_CurrentIsAStateOfAnyPart) {
    std::string problem;
    std::optional<th::Selector> line = th::ParseSelector("KaraokeLyricsLine:current", &problem);
    CHECK(line.has_value() && line->trigger == th::Trigger::Current);
    std::optional<th::Selector> words = th::ParseSelector("KaraokeLyricsLine TextBlock#LineContainer:CURRENT", &problem);
    CHECK(words.has_value() && words->trigger == th::Trigger::Current && words->parts.size() == 2);
    std::optional<th::Selector> inside = th::ParseSelector("KaraokeLyricsLine:current TextBlock", &problem);
    CHECK(inside.has_value() && inside->trigger == th::Trigger::Current && inside->statePart == 0);
    CHECK(std::string(th::TriggerName(th::Trigger::Current)) == ":current");

    th::Stylesheet sheet = th::ParseThemeStylesheet(".lyrics-words:current { color: #FFFFFFFF }\n");
    CHECK(sheet.rules.size() == 1 && sheet.rules[0].selectors.size() >= 1);
    for (const th::Selector& selector : sheet.rules.empty() ? std::vector<th::Selector>{} : sheet.rules[0].selectors) {
        CHECK(selector.trigger == th::Trigger::Current);
    }
}

TEST_CASE(Hover_CurrentShowsUnderThePointerStates) {
    struct Element final : th::HoverTracker::Access {
        std::map<std::string, th::Value, std::less<>> values{{"Background", Brush("#FF111111")}};
        std::optional<th::Value> ReadRaw(th::NodeId, std::string_view property) override {
            auto it = values.find(property);
            if (it == values.end()) return std::nullopt;
            return it->second;
        }
        bool WriteRaw(th::NodeId, std::string_view property, const th::Value& value) override {
            values[std::string(property)] = value;
            return true;
        }
    } element;
    th::HoverTracker states;
    states.Set(4, {{"Background", Brush("#FF222222")}, {"Background", Brush("#FF333333"), th::Trigger::Current}}, element);
    CHECK(states.Uses(4, th::Trigger::Current));

    states.Toggle(4, th::Trigger::Current, true, element);
    CHECK(element.values["Background"] == Brush("#FF333333"));
    states.Enter(4, element);
    CHECK(element.values["Background"] == Brush("#FF222222"));  // the pointer beats the line being sung
    states.Exit(4, element);
    CHECK(element.values["Background"] == Brush("#FF333333"));
    states.Toggle(4, th::Trigger::Current, false, element);
    CHECK(element.values["Background"] == Brush("#FF111111"));
}

TEST_CASE(Css_StateOnAnAncestorRecordsThePartItSitsOn) {
    std::string problem;
    std::optional<th::Selector> row = th::ParseSelector("Grid#Row:hover > Button#Favorite", &problem);
    CHECK(row.has_value() && row->trigger == th::Trigger::Hover && row->statePart == 0 && row->parts.size() == 2);
    std::optional<th::Selector> own = th::ParseSelector("Grid#Row Button:hover", &problem);
    CHECK(own.has_value() && own->statePart == 1);
    CHECK(!th::ParseSelector("Grid:hover Button::after", &problem));
    CHECK(problem.find("decorative image") != std::string::npos);

    th::Stylesheet sheet = th::ParseThemeStylesheet(".track-row:hover .favorite-button { opacity: 1 }\n");
    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1 && !sheet.rules[0].selectors.empty());
    for (const th::Selector& selector : sheet.rules.empty() ? std::vector<th::Selector>{} : sheet.rules[0].selectors) {
        CHECK(selector.trigger == th::Trigger::Hover);
        CHECK(selector.statePart + 1 < selector.parts.size());
        // The row itself, in each form (a playlist's TracklistGrid, an album's HoverGrid, the Songs page's HoverGrid),
        // not one of its ancestors
        const std::string& row = selector.parts[selector.statePart].type;
        const std::string& name = selector.parts[selector.statePart].name;
        CHECK(row == "TracklistGrid" || row == "HoverGrid");
        CHECK(name == "RootGrid" || name == "RowGrid");
        CHECK(selector.parts.back().name == "FavoriteButton");
    }
}

TEST_CASE(Selector_MatchedElementGivesTheNearestElementOfThePart) {
    FakeTree tree;
    tree.Add(-1, "Page", "");
    tree.Add(0, "Grid", "Row");
    tree.Add(1, "Grid", "Row");
    tree.Add(2, "Button", "Favorite");
    std::vector<th::NodeInfo> nodes = tree.Snapshot();

    th::Selector descendant = Sel("Grid#Row:hover Button");
    th::Selector child = Sel("Page:hover > Grid > Grid > Button");

    CHECK(th::MatchedElement(descendant, nodes, 3, 0) == 2);  // the nearer of the two rows
    CHECK(th::MatchedElement(descendant, nodes, 3, 1) == 3);
    CHECK(th::MatchedElement(child, nodes, 3, 0) == 0);
    CHECK(th::MatchedElement(descendant, nodes, 1, 0) == -1);  // a row is not a Button
    CHECK(th::MatchedElement(descendant, nodes, 3, 5) == -1);
}

namespace {

// Page > Grid#Row > Button#Favorite, a song's row and one of its buttons.
FakeTree MakeSongRow() {
    FakeTree tree;
    tree.Add(-1, "Page", "");
    tree.Add(0, "Grid", "Row", {{"Background", Brush("#FF000000")}});
    tree.Add(1, "Button", "Favorite", {{"Opacity", {th::ValueKind::Number, "1"}}});
    return tree;
}

constexpr const char* kRowActionsCss =
    "Grid#Row Button { opacity: 0.2; }\n"
    "Grid#Row:hover Button { opacity: 0.9; }\n";

}  // namespace

TEST_CASE(Engine_AncestorHoverShowsOnTheElementWhileThePointerIsOverTheAncestor) {
    MemoryFiles files;
    files.files["user.css"] = kRowActionsCss;
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());
    FakeTree tree = MakeSongRow();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(tree.Shown(3, "Opacity").text == "0.2");
    CHECK(log.str().find("Opacity = 0.9 (:hover of Grid#Row)") != std::string::npos);

    tree.PointerEnter(2);
    CHECK(tree.Shown(3, "Opacity").text == "0.9");
    tree.PointerEnter(3);  // over the button itself, still over the row
    tree.PointerExit(3);
    CHECK(tree.Shown(3, "Opacity").text == "0.9");

    // The next tick, under the pointer: the engine sees its own values and leaves the state alone.
    th::ThemeEngine::Report second = engine.Apply(theme, tree);
    CHECK(second.applied == 0);
    CHECK(tree.Shown(3, "Opacity").text == "0.9");

    tree.PointerExit(2);
    CHECK(tree.Shown(3, "Opacity").text == "0.2");
}

TEST_CASE(Engine_AncestorHoverGivesTheOriginalBackWhenTheThemeComesOffUnderThePointer) {
    MemoryFiles files;
    files.files["user.css"] = kRowActionsCss;
    th::Theme theme = Load(files);
    FakeTree tree = MakeSongRow();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);
    tree.PointerEnter(2);

    engine.Restore(tree);

    CHECK(engine.OriginalCount() == 0);
    CHECK(tree.Shown(3, "Opacity").text == "1");
    tree.PointerExit(2);
    tree.PointerEnter(2);  // nothing follows the row any more
    CHECK(tree.Shown(3, "Opacity").text == "1");
}

TEST_CASE(Engine_AncestorHoverComesOffWithItsRule) {
    MemoryFiles withHover;
    withHover.files["user.css"] = kRowActionsCss;
    MemoryFiles withoutHover;
    withoutHover.files["user.css"] = "Grid#Row Button { opacity: 0.2; }\n";
    FakeTree tree = MakeSongRow();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(Load(withHover), tree);
    tree.PointerEnter(2);

    engine.Apply(Load(withoutHover), tree);

    CHECK(tree.Shown(3, "Opacity").text == "0.2");
    tree.PointerExit(2);
    tree.PointerEnter(2);
    CHECK(tree.Shown(3, "Opacity").text == "0.2");
}

TEST_CASE(Engine_AncestorHoverFollowsTheRowTheElementSitsIn) {
    MemoryFiles files;
    files.files["user.css"] = kRowActionsCss;
    th::Theme theme = Load(files);
    FakeTree tree;
    tree.Add(-1, "Page", "");
    tree.Add(0, "Grid", "Row");  // id 2
    tree.Add(0, "Grid", "Row");  // id 3
    tree.Add(1, "Button", "", {{"Opacity", {th::ValueKind::Number, "1"}}});  // id 4, in the first row
    tree.Add(2, "Button", "", {{"Opacity", {th::ValueKind::Number, "1"}}});  // id 5, in the second row
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);

    tree.PointerEnter(2);
    CHECK(tree.Shown(4, "Opacity").text == "0.9");
    CHECK(tree.Shown(5, "Opacity").text == "0.2");

    // A recycled list puts the button in the other row while the pointer is over the first one.
    tree.Reparent(4, 3, -1);
    engine.Apply(theme, tree);
    CHECK(tree.Shown(4, "Opacity").text == "0.2");

    tree.PointerExit(2);
    tree.PointerEnter(3);
    CHECK(tree.Shown(4, "Opacity").text == "0.9");
    CHECK(tree.Shown(5, "Opacity").text == "0.9");
    tree.PointerExit(3);
    CHECK(tree.Shown(4, "Opacity").text == "0.2");
    CHECK(tree.Shown(5, "Opacity").text == "0.2");
}

TEST_CASE(Engine_OwnAndAncestorHoverFollowTheCascade) {
    MemoryFiles files;
    files.files["user.css"] =
        "Grid:hover Button { opacity: 0.9; }\n"
        "Button#Favorite:hover { opacity: 0.5; }\n";  // more specific: wins while both are under the pointer
    th::Theme theme = Load(files);
    FakeTree tree = MakeSongRow();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    engine.Apply(theme, tree);

    tree.PointerEnter(2);
    CHECK(tree.Shown(3, "Opacity").text == "0.9");
    tree.PointerEnter(3);
    CHECK(tree.Shown(3, "Opacity").text == "0.5");
    tree.PointerExit(3);
    CHECK(tree.Shown(3, "Opacity").text == "0.9");
    tree.PointerExit(2);
    CHECK(tree.Shown(3, "Opacity").text == "1");
}

TEST_CASE(Hover_AncestorStateShowsOnEveryElementThatWatchesIt) {
    struct Elements final : th::HoverTracker::Access {
        std::map<th::NodeId, std::map<std::string, th::Value, std::less<>>> values;
        std::optional<th::Value> ReadRaw(th::NodeId id, std::string_view property) override {
            auto it = values[id].find(property);
            if (it == values[id].end()) return std::nullopt;
            return it->second;
        }
        bool WriteRaw(th::NodeId id, std::string_view property, const th::Value& value) override {
            auto it = values[id].find(property);
            if (it == values[id].end()) return false;
            it->second = value;
            return true;
        }
    } elements;
    const th::Value rest{th::ValueKind::Number, "0.2"};
    const th::Value lit{th::ValueKind::Number, "0.9"};
    for (th::NodeId id : {5, 6, 7}) elements.values[id]["Opacity"] = rest;
    const std::vector<th::HoverValue> watchRow{{"Opacity", lit, th::Trigger::Hover, 9}};
    th::HoverTracker states;
    states.Set(5, watchRow, elements);
    states.Set(6, watchRow, elements);

    CHECK(states.Uses(9, th::Trigger::Hover) && states.WatchedByOthers(9, th::Trigger::Hover));
    CHECK(!states.Uses(5, th::Trigger::Hover));
    CHECK(states.WatchedBy(5) == std::vector<th::NodeId>{9});
    CHECK(!states.ValueOf(5, "Opacity"));  // not a value of the element's own states

    states.Enter(9, elements);
    CHECK(elements.values[5]["Opacity"] == lit && elements.values[6]["Opacity"] == lit);
    states.Set(7, watchRow, elements);  // a button the row shows once the pointer is already over it
    CHECK(elements.values[7]["Opacity"] == lit);

    states.Forget(9, elements);  // the row is gone: its buttons put back what was underneath
    CHECK(elements.values[5]["Opacity"] == rest && elements.values[6]["Opacity"] == rest);
    CHECK(elements.values[7]["Opacity"] == rest);

    states.Enter(9, elements);
    for (th::NodeId id : {5, 6, 7}) states.Set(id, {}, elements);
    states.Set(5, watchRow, elements);  // no element watched the row in between: it starts outside the state
    CHECK(elements.values[5]["Opacity"] == rest);
}

TEST_CASE(Engine_HoverFollowsThemeChangesWithoutLeaking) {
    MemoryFiles withHover;
    withHover.files["user.css"] = "Button { background: #FF111111; }\nButton:hover { opacity: 0.5; }\n";
    MemoryFiles otherHover;
    otherHover.files["user.css"] = "Button { background: #FF333333; }\nButton:hover { opacity: 0.8; background: #FF444444; }\n";
    MemoryFiles noHover;
    noHover.files["user.css"] = "Button { background: #FF111111; }\n";

    FakeTree tree = MakeButtonPage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(Load(withHover), tree);
    tree.PointerEnter(2);
    CHECK(tree.Shown(2, "Opacity").text == "0.5");

    // Edited live under the pointer: the new hover values show at once, the new base waits underneath.
    engine.Apply(Load(otherHover), tree);
    CHECK(tree.Shown(2, "Opacity").text == "0.8");
    CHECK(tree.Shown(2, "Background").text == "#FF444444");
    CHECK(tree.handlersAttached == 1);
    tree.PointerExit(2);
    CHECK(tree.Shown(2, "Background").text == "#FF333333");
    CHECK(tree.Shown(2, "Opacity").text == "1");

    // The :hover rule is gone: the hover comes off and the handlers with it.
    engine.Apply(Load(noHover), tree);
    CHECK(tree.handlersRemoved == 1);
    CHECK(tree.followed.empty());
    CHECK(engine.OriginalCount() == 1);

    // An element that goes away takes its hover with it.
    engine.Apply(Load(withHover), tree);
    CHECK(tree.handlersAttached == 2);
    CHECK(engine.OriginalCount() == 2);
    tree.Remove(2);
    engine.Apply(Load(withHover), tree);
    CHECK(engine.OriginalCount() == 0);
    engine.Restore(tree);
}

TEST_CASE(Engine_GivesBackToAnElementTakenOutOfTheInterface) {
    MemoryFiles files;
    files.files["user.css"] = "Button { background: #FF111111; }\nButton:hover { opacity: 0.5; }\n";
    th::Theme theme = Load(files);
    FakeTree tree = MakeButtonPage();
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    engine.Apply(theme, tree);
    CHECK(engine.OriginalCount() == 2);  // the background, and the hover to take off

    // A menu closes: WinUI takes its entries out of the tree and keeps them for the next opening.
    tree.Detach(2);
    engine.Apply(theme, tree);
    CHECK(engine.OriginalCount() == 2);

    // Back in the tree, the theme's values are still in place.
    tree.Detach(2, false);
    th::ThemeEngine::Report again = engine.Apply(theme, tree);
    CHECK(again.applied == 0);

    // The theme comes off while the menu is closed: the entry gets its own values back all the same.
    tree.Detach(2);
    engine.Restore(tree);
    CHECK(tree.Shown(2, "Background").text == "#FF000000");
    CHECK(tree.handlersRemoved == 1);
    CHECK(engine.OriginalCount() == 0);
}

// The search box's buttons have a padding of 0,0,-2,0, which a theme template's Border refuses (WinUI then stops Apple
// Music): their own template comes back before that padding, when the theme comes off or stops giving them anything.
TEST_CASE(Engine_GivesATemplateBackBeforeTheOtherValues) {
    MemoryFiles files;
    files.files["templates/button.xaml"] = "<ControlTemplate />";
    files.files["user.css"] = "Button { padding: 8; template: url(templates/button.xaml); }\n";
    th::Theme theme = Load(files);
    MemoryFiles plainFiles;
    plainFiles.files["user.css"] = "Grid { opacity: 0.5; }\n";
    th::Theme plain = Load(plainFiles);
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });

    for (bool restore : {true, false}) {
        FakeTree tree;
        tree.Add(-1, "Button", "QueryButton",
                 {{"Padding", {th::ValueKind::Thickness, "0,0,-2,0"}}, {"Template", {th::ValueKind::Opaque, "handle:1"}}});
        th::ThemeEngine engine(journal);
        engine.Apply(theme, tree);
        CHECK(tree.Shown(1, "Template").kind == th::ValueKind::Template);

        tree.written.clear();
        if (restore) {
            engine.Restore(tree);
        } else {
            engine.Apply(plain, tree);
        }
        CHECK(tree.written == std::vector<std::string>({"Template", "Padding"}));
        CHECK(tree.Shown(1, "Padding").text == "0,0,-2,0");
    }
}

TEST_CASE(Hover_ValueOfGivesTheHoverValueWithOrWithoutThePointer) {
    struct Element final : th::HoverTracker::Access {
        std::map<std::string, th::Value, std::less<>> values{{"Background", Brush("#FF111111")}};
        std::optional<th::Value> ReadRaw(th::NodeId, std::string_view property) override {
            auto it = values.find(property);
            if (it == values.end()) return std::nullopt;
            return it->second;
        }
        bool WriteRaw(th::NodeId, std::string_view property, const th::Value& value) override {
            values[std::string(property)] = value;
            return true;
        }
    } element;
    th::HoverTracker hover;

    hover.Set(7, {{"Background", Brush("#FF222222")}}, element);
    CHECK(hover.ValueOf(7, "Background") == Brush("#FF222222"));  // before the pointer comes
    hover.Enter(7, element);
    CHECK(hover.ValueOf(7, "Background") == Brush("#FF222222"));
    CHECK(element.values["Background"] == Brush("#FF222222"));
    CHECK(!hover.ValueOf(7, "Foreground"));
    CHECK(!hover.ValueOf(8, "Background"));

    hover.Set(7, {}, element);
    CHECK(!hover.ValueOf(7, "Background"));
    CHECK(element.values["Background"] == Brush("#FF111111"));
}

TEST_CASE(Hover_ARefusedPropertyLeavesTheOthersAndItsStateClean) {
    struct Element final : th::HoverTracker::Access {
        std::map<std::string, th::Value, std::less<>> values{{"Background", Brush("#FF111111")},
                                                             {"Foreground", Brush("#FFAAAAAA")}};
        bool refuseBackground = false;
        std::optional<th::Value> ReadRaw(th::NodeId, std::string_view property) override {
            auto it = values.find(property);
            if (it == values.end()) return std::nullopt;
            return it->second;
        }
        bool WriteRaw(th::NodeId, std::string_view property, const th::Value& value) override {
            if (refuseBackground && property == "Background") throw std::runtime_error("refused");
            values[std::string(property)] = value;
            return true;
        }
    } element;
    th::HoverTracker hover;
    hover.Set(7, {{"Background", Brush("#FF222222")}, {"Foreground", Brush("#FFBBBBBB")}}, element);
    hover.Enter(7, element);
    CHECK(element.values["Foreground"] == Brush("#FFBBBBBB"));

    // The template changed under the pointer: Background is refused, Foreground still comes back.
    element.refuseBackground = true;
    hover.Exit(7, element);
    CHECK(element.values["Foreground"] == Brush("#FFAAAAAA"));

    // Nothing is left shown: the next visit shows both values again once the element takes them.
    element.refuseBackground = false;
    hover.Enter(7, element);
    CHECK(element.values["Background"] == Brush("#FF222222"));
    CHECK(element.values["Foreground"] == Brush("#FFBBBBBB"));
}

TEST_CASE(Engine_NewPropertiesRestoreExactly) {
    MemoryFiles files;
    files.files["images/glass.png"] = "PNG";
    files.files["user.css"] =
        "Grid#Card {\n"
        "    background: linear-gradient(135deg, #1C1C1E, #2C2C2E);\n"
        "    border-color: url(images/glass.png) cover;\n"
        "    corner-radius: 16 16 4 4;\n"
        "    horizontal-alignment: center;\n"
        "    vertical-alignment: top;\n"
        "    grid-row: 1;\n"
        "    grid-column-span: 2;\n"
        "    z-index: 3;\n"
        "    transform: rotate(2deg);\n"
        "    transform-origin: center;\n"
        "    box-shadow: 24px;\n"
        "}\n"
        "Border { backdrop: acrylic(#202020, 0.7); }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree;
    tree.Add(-1, "Grid", "Card",
             {{"Background", {th::ValueKind::Opaque, "handle:7"}},
              {"BorderBrush", Brush("#FF000000")},
              {"CornerRadius", {th::ValueKind::Thickness, "0,0,0,0"}},
              {"HorizontalAlignment", {th::ValueKind::Keyword, "Stretch"}},
              {"VerticalAlignment", {th::ValueKind::Keyword, "Stretch"}},
              {"Grid.Row", {th::ValueKind::Number, "0"}},
              {"Grid.ColumnSpan", {th::ValueKind::Number, "1"}},
              {"Canvas.ZIndex", {th::ValueKind::Number, "0"}},
              {"RenderTransform", {th::ValueKind::Opaque, "handle:8"}},
              {"RenderTransformOrigin", {th::ValueKind::Point, "0,0"}},
              {"Shadow", {th::ValueKind::Opaque, "handle:9"}}});
    tree.Add(0, "Border", "", {{"Background", Brush("#FFFFFFFF")}});
    std::map<std::string, th::Value> before = tree.elements[0].properties;

    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);
    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK(first.applied == 12);
    CHECK(first.refused == 0);
    std::map<std::string, th::Value>& card = tree.elements[0].properties;
    CHECK(card["Background"] == (th::Value{th::ValueKind::Gradient, "0,0,1,1;#FF1C1C1E@0;#FF2C2C2E@1"}));
    CHECK(card["BorderBrush"].text == "C:/themes/test/images/glass.png|UniformToFill");
    CHECK(card["CornerRadius"].text == "4,16,16,4");
    CHECK(card["HorizontalAlignment"].text == "Center");
    CHECK(card["Grid.ColumnSpan"].text == "2");
    CHECK(card["RenderTransform"] == (th::Value{th::ValueKind::Transform, "1,1,2,0,0"}));
    CHECK(card["RenderTransformOrigin"].text == "0.5,0.5");
    CHECK(card["Shadow"] == (th::Value{th::ValueKind::Shadow, "24"}));
    CHECK(tree.elements[1].properties["Background"] == (th::Value{th::ValueKind::Acrylic, "#FF202020;0.7"}));

    CHECK(engine.Apply(theme, tree).applied == 0);

    engine.Restore(tree);
    CHECK(tree.elements[0].properties == before);
    CHECK(tree.elements[1].properties["Background"].text == "#FFFFFFFF");
}

TEST_CASE(Theme_KeyframesGiveTracksToTheAnimationsThatNameThem) {
    MemoryFiles files;
    files.files["user.css"] =
        ":root { --turn: 360deg; }\n"
        "TextBlock { animation: pulse 2s infinite alternate; }\n"
        "@keyframes pulse {\n"
        "    from { opacity: 1; transform: scale(1) }\n"
        "    to { opacity: .6; transform: scale(1.05) rotate(var(--turn)) }\n"
        "}\n"
        "@keyframes glow { to { width: 200px } }\n"
        "Grid { animation: glow 1s }\n";
    th::Theme theme = Load(files);

    using Channel = th::AnimationTrack::Channel;
    auto pulse = theme.keyframes.find("pulse");
    CHECK(pulse != theme.keyframes.end());
    if (pulse != theme.keyframes.end()) {
        // No translation track: it stays at none in every stop.
        CHECK(pulse->second == (th::KeyframeTracks{{Channel::Opacity, {{0, 1, 0}, {1, 0.6, 0}}},
                                                   {Channel::Scale, {{0, 1, 1}, {1, 1.05, 1.05}}},
                                                   {Channel::Rotation, {{0, 0, 0}, {1, 360, 0}}}}));
    }
    CHECK(!ProblemContaining(theme, "\"width\" does not animate").empty());
    CHECK(!ProblemContaining(theme, "animates nothing").empty());  // glow
    CHECK(OwnRules(theme) == 1);
    if (OwnRules(theme) == 1) {
        CHECK(theme.assignments[0].property == "Animation");
        std::optional<std::vector<th::Animation>> animations = th::DecodeAnimations(theme.assignments[0].value.text);
        CHECK(animations && animations->size() == 1 && (*animations)[0].tracks == pulse->second);
    }

    // A snippet runs the keyframes of the theme it is applied on.
    MemoryFiles snippetFiles;
    snippetFiles.files["user.css"] = "Border { animation: pulse 1s }\n";
    th::Theme snippet = th::LoadSnippet("glow", "C:/snippets/glow", snippetFiles, &theme);
    CHECK(snippet.problems.empty());
    CHECK(snippet.assignments.size() == 1 && snippet.assignments[0].value.kind == th::ValueKind::Animation);
}

TEST_CASE(Engine_StartsAnAnimationOnceAndTakesItOffWithTheTheme) {
    MemoryFiles files;
    files.files["user.css"] =
        "#Cover { animation: spin 20s linear infinite; }\n"
        "@keyframes spin { to { transform: rotate(360deg) } }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree;
    th::NodeId cover = tree.Add(-1, "Image", "Cover", {{"Animation", {th::ValueKind::Animation, ""}}});
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report report = engine.Apply(theme, tree);
    CHECK(report.applied == 1 && report.refused == 0);
    std::optional<std::vector<th::Animation>> running = th::DecodeAnimations(tree.Shown(cover, "Animation").text);
    CHECK(running && running->size() == 1 && (*running)[0].iterations == 0);
    CHECK(engine.Apply(theme, tree).applied == 0);  // the same animation is not started again
    engine.Restore(tree);
    CHECK(tree.Shown(cover, "Animation").text.empty());
}

TEST_CASE(Engine_SaysWhyAnElementRefusesAnAnimation) {
    MemoryFiles files;
    files.files["user.css"] = "#Play { animation: pop 1s }\n@keyframes pop { 50% { transform: scale(1.2) } }\n";
    th::Theme theme = Load(files);

    FakeTree tree;
    tree.Add(-1, "AppBarButton", "Play", {{"Animation", {th::ValueKind::Animation, ""}}});
    tree.refusedProperties.insert("Animation");
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    CHECK(engine.Apply(theme, tree).refused == 1);
    CHECK(log.str().find("\"AppBarButton#Play\" refused the animation") != std::string::npos);
}

TEST_CASE(Theme_ArtworkColoursAreVariablesWithAFallback) {
    MemoryFiles files;
    files.files["user.css"] = ".sidebar { background: var(--art-1, #102030); }\n.content { background: #40var(--art-1-hex, 102030); }\n";
    CHECK(Assigned(Load(files), ".sidebar", "Background") == "#FF102030");
    th::LoadOptions options;
    options.artwork = {{"art-1", "#c04020"}, {"art-1-hex", "c04020"}};
    CHECK(Assigned(Load(files, options), ".sidebar", "Background") == "#FFC04020");
    CHECK(Assigned(Load(files, options), ".content", "Background") == "#40C04020");
}

TEST_CASE(Theme_ASnippetSeesTheArtworkColoursWithoutATheme) {
    // Album colours alone, over Apple Music's own look: the page's colours reach it all the same.
    MemoryFiles files;
    files.files["user.css"] = ".list-page { background: #E6var(--page-art-3-hex, 000000); }\n";
    th::LoadOptions options;
    options.artwork = {{"page-art-3", "#761a0e"}, {"page-art-3-hex", "761a0e"}};
    th::Theme snippet = th::LoadSnippet("album-colors", "C:/snippets/album-colors", files, nullptr, options);
    CHECK(Assigned(snippet, ".list-page", "Background") == "#E6761A0E");
}

TEST_CASE(Worker_ReloadsForANewArtworkOnlyWhenTheThemeUsesIt) {
    ampify::test::ScratchDir kit("worker-artwork");
    WriteFile(kit / "themes" / "art" / "user.css", ".sidebar { background: var(--art-1, #000000); }\n");
    WriteFile(kit / "themes" / "plain" / "user.css", ".sidebar { background: #000000; }\n");
    ampify::Settings settings;
    settings.Set("theme.active", "art");
    th::ThemeWorker worker(kit);
    th::SessionRequest first = worker.Tick(settings, 600);
    worker.SetArtwork({{"art-1", "#112233"}});
    th::SessionRequest second = worker.Tick(settings, 600);
    CHECK(second.generation > first.generation);
    CHECK(!first.artworkOnly);
    CHECK(second.artworkOnly);  // the session keeps its log and refusals for a new song's colours
    CHECK(second.theme && Assigned(*second.theme, ".sidebar", "Background") == "#FF112233");
    CHECK(worker.Tick(settings, 600).generation == second.generation);

    settings.Set("theme.active", "plain");
    th::SessionRequest plain = worker.Tick(settings, 600);
    CHECK(!plain.artworkOnly);
    worker.SetArtwork({{"art-1", "#445566"}});
    CHECK(worker.Tick(settings, 600).generation == plain.generation);
    std::filesystem::remove_all(kit);
}

// The kit lies under the profile folder, whose name may hold any letter, and a folder of the kit may be named by hand
// in any language: the theme thread finds the theme, its image and the snippet all the same.
TEST_CASE(Worker_FindsTheThemeItsImageAndASnippetUnderFoldersNamedBeyondAscii) {
    ampify::test::ScratchDir scratch("worker-profile");
    const std::filesystem::path kit = scratch / ampify::Utf8ToPath("José 한글") / "Ampify";
    WriteFile(kit / "themes" / "art" / "user.css", ".sidebar { background: url(images/bg.png); }\n");
    WriteFile(kit / "themes" / "art" / "images" / "bg.png", "PNG");
    WriteFile(kit / "snippets" / ampify::Utf8ToPath("한글") / "user.css", ".sidebar { opacity: 0.5; }\n");
    ampify::Settings settings;
    settings.Set("theme.active", "art");
    settings.SetBool(ampify::ElementRef{ampify::ElementKind::Snippet, "한글"}.EnabledKey(), true);

    th::ThemeWorker worker(kit);
    th::SessionRequest request = worker.Tick(settings, 600);
    CHECK(request.theme && request.theme->usable);
    const std::string image = request.theme ? Assigned(*request.theme, ".sidebar", "Background") : "";
    CHECK(std::filesystem::is_regular_file(ampify::Utf8ToPath(th::DecodeImage(image).path)));
    CHECK(request.snippets.size() == 1);
    CHECK(!request.snippets.empty() && OwnRules(*request.snippets[0]) == 1);
}

TEST_CASE(Worker_EveryInputStartsANewGeneration) {
    ampify::test::ScratchDir kit("worker-inputs");
    WriteFile(kit / "themes" / "pane" / "user.css", ".sidebar { opacity: 0.5; }\n");
    ampify::Settings settings;
    settings.Set("theme.active", "pane");
    th::ThemeWorker worker(kit);
    th::SessionRequest first = worker.Tick(settings, 600);
    CHECK(worker.Tick(settings, 600).generation == first.generation);  // nothing changed

    settings.Set(ampify::kThemeScriptKey, "0");
    th::SessionRequest noScript = worker.Tick(settings, 600);
    CHECK(noScript.generation > first.generation);

    WriteFile(kit / "resource-keys.txt", "# allowed\nAccentFillColorDefaultBrush\n");
    th::SessionRequest keys = worker.Tick(settings, 600);
    CHECK(keys.generation > noScript.generation);
    std::filesystem::remove_all(kit);
}

TEST_CASE(Worker_AllowedKeysSkipCommentsAndLineEnds) {
    CHECK(!th::ParseAllowedKeys(std::nullopt));
    std::optional<std::set<std::string>> keys = th::ParseAllowedKeys(std::string("# list\r\nA \r\n\r\nB"));
    CHECK(keys && *keys == (std::set<std::string>{"A", "B"}));
    CHECK(th::ParseAllowedKeys(std::string()) == std::optional<std::set<std::string>>(std::set<std::string>{}));
}

TEST_CASE(Worker_GlassLevelLightensTheThemeAndItsSnippets) {
    ampify::test::ScratchDir kit("worker-glass");
    WriteFile(kit / "themes" / "pane" / "user.css", ".sidebar { backdrop: acrylic(#FF141822, 0.72); box-shadow: 28px; }\n");
    WriteFile(kit / "snippets" / "frost" / "user.css", ".content { backdrop: acrylic(#FF000000, 0.5); }\n");
    ampify::Settings settings;
    settings.Set("theme.active", "pane");
    settings.Set("snippets.frost.enabled", "1");
    th::ThemeWorker worker(kit);
    th::SessionRequest full = worker.Tick(settings, 600);
    CHECK(full.theme && OwnRules(*full.theme) == 2);

    settings.Set(ampify::kGlassChoiceKey, "eco");
    th::SessionRequest eco = worker.Tick(settings, 600);
    CHECK(eco.generation > full.generation);
    CHECK(eco.theme && OwnRules(*eco.theme) == 1);
    CHECK(eco.theme && Assigned(*eco.theme, ".sidebar", "Background") == "#F7141822");
    CHECK(eco.snippets.size() == 1 && eco.snippets[0]->assignments.size() == 1 &&
          eco.snippets[0]->assignments[0].value.kind == th::ValueKind::Color);
    std::filesystem::remove_all(kit);
}

TEST_CASE(Worker_ReloadsForANewPageArtworkWhenTheThemeUsesIt) {
    ampify::test::ScratchDir kit("worker-page-artwork");
    WriteFile(kit / "themes" / "page" / "user.css", ".sidebar { background: var(--page-art-1, #000000); }\n");
    ampify::Settings settings;
    settings.Set("theme.active", "page");
    th::ThemeWorker worker(kit);
    th::SessionRequest first = worker.Tick(settings, 600);
    worker.SetArtwork({{"page-art-1", "#778899"}});
    th::SessionRequest second = worker.Tick(settings, 600);
    CHECK(second.generation > first.generation);
    CHECK(second.theme && Assigned(*second.theme, ".sidebar", "Background") == "#FF778899");
    std::filesystem::remove_all(kit);
}

TEST_CASE(Artwork_VariablesGiveReadableText) {
    ampify::ExtractedColors light;
    light.prominent = {240, 230, 200};
    light.vibrant = {200, 40, 40};
    light.darkVibrant = {60, 10, 10};
    std::map<std::string, std::string> variables = ampify::ArtworkVariables(light);
    CHECK(variables["art-1"] == "#f0e6c8");
    CHECK(variables["art-2"] == "#c82828");
    CHECK(variables["art-3"] == "#3c0a0a");
    CHECK(variables["art-surface"] == "#210d10");
    CHECK(variables["art-surface-hex"] == "210d10");
    CHECK(variables["art-text"] == "#000000");
    CHECK(variables["art-1-hex"] == "f0e6c8");
    ampify::ExtractedColors dark;
    dark.prominent = {20, 20, 40};
    CHECK(ampify::ArtworkVariables(dark)["art-text"] == "#ffffff");
    // A pale artwork's "dark" colour is darkened until white text reads on it.
    ampify::ExtractedColors pale;
    pale.darkVibrant = {220, 200, 180};
    std::string art3 = ampify::ArtworkVariables(pale)["art-3"];
    int r = std::stoi(art3.substr(1, 2), nullptr, 16), g = std::stoi(art3.substr(3, 2), nullptr, 16);
    CHECK(r < 120 && g < 110);
}

TEST_CASE(Artwork_BgraPremultipliedReadsAsStraightRgba) {
    // Two pixels of the same red: opaque, and at half alpha (premultiplied, so its channels are halved).
    const uint8_t bgra[] = {0, 0, 200, 255, 0, 0, 100, 128};
    std::optional<ampify::ExtractedColors> colors = ampify::ExtractColorsFromBgra(bgra, sizeof bgra, 2, 1);
    CHECK(colors.has_value());
    CHECK(colors->prominent.r >= 195 && colors->prominent.g == 0 && colors->prominent.b == 0);
    CHECK(!ampify::ExtractColorsFromBgra(bgra, sizeof bgra, 3, 1).has_value());  // the size does not match
}

TEST_CASE(AlbumPanel_TakesTheArtworksColourWhenItReads) {
    ampify::ExtractedColors navy;
    navy.prominent = {20, 30, 70};
    navy.palette = {{{20, 30, 70}, 900}, {{60, 70, 110}, 300}, {{250, 210, 120}, 120}};
    ampify::AlbumColors colors = ampify::AlbumPanelColors(navy);
    CHECK(colors.background == (ampify::Rgb{20, 30, 70}));
    CHECK(colors.text == (ampify::Rgb{250, 210, 120}));  // the cover's own gold, not a plain white
}

TEST_CASE(AlbumPanel_FallsBackToBlackOrWhite) {
    ampify::ExtractedColors pale;  // nothing of the artwork reads on its own background
    pale.prominent = {235, 230, 220};
    pale.palette = {{{235, 230, 220}, 900}, {{200, 190, 180}, 100}};
    pale.lightVibrant = pale.vibrant = pale.darkVibrant = {210, 200, 190};
    CHECK(ampify::AlbumPanelColors(pale).text == (ampify::Rgb{0, 0, 0}));
    ampify::ExtractedColors dark;
    dark.prominent = {15, 15, 20};
    dark.palette = {{{15, 15, 20}, 900}, {{40, 40, 45}, 100}};
    dark.lightVibrant = dark.vibrant = dark.darkVibrant = {50, 50, 60};
    CHECK(ampify::AlbumPanelColors(dark).text == (ampify::Rgb{255, 255, 255}));
}

TEST_CASE(Artwork_LumaAndSaturationArePlainNumbers) {
    ampify::ExtractedColors grey;
    grey.prominent = {128, 128, 128};
    CHECK(ampify::ArtworkVariables(grey)["art-luma"] == "0.50");
    CHECK(ampify::ArtworkVariables(grey)["art-sat"] == "0.00");
    ampify::ExtractedColors red;
    red.prominent = {255, 0, 0};
    CHECK(ampify::ArtworkVariables(red)["art-luma"] == "0.30");
    CHECK(ampify::ArtworkVariables(red)["art-sat"] == "1.00");
}

TEST_CASE(Accent_ArtworkValueIsRecognisedAndKeptLegible) {
    CHECK(th::IsArtworkAccent("artwork"));
    CHECK(!th::IsArtworkAccent("FA2D48"));
    CHECK(!th::IsArtworkAccent(""));
    const th::Argb white{0xFF, 0xFF, 0xFF, 0xFF};
    const th::Argb black{0xFF, 0x00, 0x00, 0x00};
    const th::Argb red{0xFF, 0xC8, 0x28, 0x28};
    CHECK(!(th::LegibleAccent(white) == white));  // a white accent vanishes on a light page
    CHECK(!(th::LegibleAccent(black) == black));  // and a black one on a dark page
    CHECK(th::LegibleAccent(red) == red);         // a mid tone stays as the artwork gave it
    CHECK(th::ArtworkAccent({{"art-2", "#c82828"}}) == red);
    CHECK(!th::ArtworkAccent({{"art-1", "#c82828"}}));  // the accent is the vibrant colour
    // A black and white cover's grey is no accent: the theme's own stays.
    CHECK(!th::ArtworkAccent({{"art-2", "#818877"}}));
    CHECK(th::ArtworkAccent({{"art-2", "#8a7a62"}}).has_value());  // a faded sepia is one
}

TEST_CASE(Accent_OfADarkCoverReadsOnTheThemesPages) {
    MemoryFiles files;
    files.files["colors.ini"] = "[Night]\nSolidBackgroundFillColorBaseBrush = 0B0F14\nAccentFillColorDefaultBrush = 4FD1FF\n";
    files.files["user.css"] = ".scrubber { color: var(--art-accent, #FFFFFF); }\n";
    th::LoadOptions options;
    options.artwork = {{"art-2", "#1f4e79"}, {"art-3", "#16324a"}};
    options.accent = th::Argb{0xFF, 0x1F, 0x4E, 0x79};

    // From the cover: lighter, until small text in it reads on a page tinted by the cover.
    options.accentFromArtwork = true;
    th::Theme fromCover = Load(files, options);
    std::optional<th::Argb> accent = th::ParseColor(ResourceValue(fromCover, "AccentFillColorDefaultBrush"));
    const th::Argb page{0xFF, 0x16, 0x32, 0x4A};
    CHECK(accent && (th::RelativeLuminance(*accent) + 0.05) / (th::RelativeLuminance(page) + 0.05) >= 4.5);
    CHECK(Assigned(fromCover, ".scrubber", "Foreground") == th::ToXamlColor(*accent));

    // Chosen by a person: left as it is.
    options.accentFromArtwork = false;
    CHECK(ResourceValue(Load(files, options), "AccentFillColorDefaultBrush") == "#FF1F4E79");
}

TEST_CASE(Worker_AccentArtworkFollowsTheSongAndReloadsOnlyWhenItMoves) {
    ampify::test::ScratchDir kit("worker-accent-artwork");
    ampify::Settings settings;
    settings.Set("theme.accent", "artwork");
    th::ThemeWorker worker(kit);
    th::SessionRequest waiting = worker.Tick(settings, 600);
    CHECK(!waiting.theme);  // no artwork yet: the theme's own
    worker.SetArtwork({{"art-2", "#c82828"}});
    th::SessionRequest red = worker.Tick(settings, 600);
    CHECK(red.generation > waiting.generation);
    CHECK(red.theme && ResourceValue(*red.theme, "AccentFillColorDefaultBrush") == "#FFC82828");
    CHECK(worker.Tick(settings, 600).generation == red.generation);
    worker.SetArtwork({{"art-2", "#c82828"}, {"art-1", "#101010"}});  // a change that moves no accent
    CHECK(worker.Tick(settings, 600).generation == red.generation);
    worker.SetArtwork({{"art-2", "#2060c0"}});
    CHECK(worker.Tick(settings, 600).generation > red.generation);
    std::filesystem::remove_all(kit);
}

TEST_CASE(Selector_PlayerWindowsTakeOnlyRulesThatNameThem) {
    std::vector<th::NodeInfo> nodes(3);
    nodes[0].type = "FullScreenPlayerPage";
    nodes[0].player = true;
    nodes[1].type = "TransportControl";
    nodes[1].parent = 0;
    nodes[1].player = true;
    nodes[2].type = "TransportControl";  // the main window's
    std::optional<th::Selector> plain = th::ParseSelector("TransportControl");
    std::optional<th::Selector> scoped = th::ParseSelector("FullScreenPlayerPage TransportControl");
    CHECK(plain && scoped);
    CHECK(th::Matches(*plain, nodes, 2));
    CHECK(!th::Matches(*plain, nodes, 1));
    CHECK(th::Matches(*scoped, nodes, 1));
    CHECK(!th::Matches(*scoped, nodes, 2));
}

TEST_CASE(Properties_ConvertTheTextPropertiesOfCss) {
    th::Palette palette;
    MemoryFiles files;

    // CharacterSpacing counts thousandths of an em; pixels wait for the element's font size.
    CHECK(Converted("letter-spacing", "0.05em", palette, files) == "50");
    CHECK(Converted("letter-spacing", "-0.02em", palette, files) == "-20");
    CHECK(Converted("letter-spacing", "2px", palette, files) == "2px");
    CHECK(Converted("letter-spacing", "normal", palette, files) == "0");
    CHECK(Converted("letter-spacing", "2", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("letter-spacing", "1rem", palette, files).rfind("PROBLEM", 0) == 0);

    // LineHeight is in pixels; a plain number, a percentage or an em is a factor of the font size.
    CHECK(Converted("line-height", "20px", palette, files) == "20");
    CHECK(Converted("line-height", "1.5", palette, files) == "1.5em");
    CHECK(Converted("line-height", "150%", palette, files) == "1.5em");
    CHECK(Converted("line-height", "1.2em", palette, files) == "1.2em");
    CHECK(Converted("line-height", "normal", palette, files) == "0");
    CHECK(Converted("line-height", "-1", palette, files).rfind("PROBLEM", 0) == 0);
    CHECK(Converted("line-height", "-2px", palette, files).rfind("PROBLEM", 0) == 0);

    CHECK(Converted("text-align", "center", palette, files) == "Center");
    CHECK(Converted("text-align", "start", palette, files) == "Left");
    CHECK(Converted("text-align", "END", palette, files) == "Right");
    CHECK(Converted("text-align", "justify", palette, files) == "Justify");
    std::string middle = Converted("text-align", "middle", palette, files);
    CHECK(middle.rfind("PROBLEM", 0) == 0 && middle.find("left, start, center") != std::string::npos);
    CHECK(Converted("font-style", "italic", palette, files) == "Italic");
    CHECK(Converted("font-style", "normal", palette, files) == "Normal");
    CHECK(Converted("text-overflow", "ellipsis", palette, files) == "CharacterEllipsis");
    CHECK(Converted("text-overflow", "clip", palette, files) == "None");
    CHECK(Converted("white-space", "nowrap", palette, files) == "NoWrap");
    CHECK(Converted("white-space", "normal", palette, files) == "Wrap");
    CHECK(Converted("white-space", "pre", palette, files).rfind("PROBLEM", 0) == 0);

    // display: none hides, as Spicetify snippets write it; a layout mode shows.
    CHECK(th::FindProperty("display") && th::FindProperty("display")->xaml == "Visibility");
    CHECK(Converted("display", "none", palette, files) == "Collapsed");
    CHECK(Converted("display", "flex", palette, files) == "Visible");
    CHECK(Converted("display", "block", palette, files) == "Visible");
    CHECK(Converted("display", "ruby", palette, files).rfind("PROBLEM", 0) == 0);

    // XAML's TextBlock has no letter case: text-transform stays unknown, with a hint.
    CHECK(th::FindProperty("text-transform") == nullptr);
    CHECK(th::PropertyHint("text-transform").find("not available") != std::string_view::npos);
}

TEST_CASE(Properties_MeasureAgainstTheFontSize) {
    th::Value pixels{th::ValueKind::Number, "2px"};
    th::Value factor{th::ValueKind::Length, "1.5em"};
    th::Value plain{th::ValueKind::Number, "50"};
    th::Value size16{th::ValueKind::Length, "16"};
    th::Value size14{th::ValueKind::Length, "14"};
    th::Value none{th::ValueKind::Length, "0"};
    CHECK(th::NeedsFontSize(pixels));
    CHECK(th::NeedsFontSize(factor));
    CHECK(!th::NeedsFontSize(plain));

    std::optional<th::Value> spacing = th::ApplyFontSize(pixels, size16);
    CHECK(spacing && spacing->kind == th::ValueKind::Number && spacing->text == "125");
    std::optional<th::Value> height = th::ApplyFontSize(factor, size14);
    CHECK(height && height->kind == th::ValueKind::Length && height->text == "21");
    CHECK(!th::ApplyFontSize(factor, none));
    CHECK(!th::ApplyFontSize(plain, size14));
}

TEST_CASE(Theme_AnUnknownPropertyNamesItsAmpifyEquivalent) {
    MemoryFiles files;
    files.files["user.css"] =
        "Grid {\n"
        "    backdrop-filter: blur(10px);\n"
        "    justify-content: center;\n"
        "    gap: 8px;\n"
        "    cursor: pointer;\n"
        "    background-color: #101010;\n"
        "    bogus: 1;\n"
        "}\n";
    th::Theme theme = Load(files);

    CHECK(ProblemContaining(theme, "\"backdrop-filter\" is unknown").find("backdrop: acrylic(") != std::string::npos);
    CHECK(ProblemContaining(theme, "\"justify-content\" is unknown").find("horizontal-alignment") != std::string::npos);
    CHECK(ProblemContaining(theme, "\"gap\" is unknown").find("margin") != std::string::npos);
    CHECK(ProblemContaining(theme, "\"cursor\" is unknown").find("not available in Apple Music") != std::string::npos);
    CHECK(ProblemContaining(theme, "\"background-color\" is unknown").find("use background") != std::string::npos);
    std::string bogus = ProblemContaining(theme, "\"bogus\" is unknown, ignored");
    CHECK(!bogus.empty() && bogus.find('(') == std::string::npos);
    CHECK(th::PropertyHint("Align-Items").find("vertical-alignment") != std::string_view::npos);
    CHECK(th::PropertyHint("border-radius").empty());  // a known property needs no hint
    CHECK(th::PropertyHint("overflow").empty());
    CHECK(th::PropertyHint("overflow-y").find("overflow: hidden") != std::string_view::npos);
}

TEST_CASE(Engine_AppliesTextPropertiesAndRestoresThem) {
    MemoryFiles files;
    files.files["user.css"] =
        "TextBlock#Title { letter-spacing: 2px; line-height: 1.5; text-align: center; font-style: italic;\n"
        "    text-overflow: ellipsis; white-space: nowrap; }\n"
        "TextBlock#Title:hover { letter-spacing: 4px; }\n"
        "TextBlock#Caption { letter-spacing: 1px; font-size: 20px; line-height: 18px; }\n"
        "#Ad { display: none; }\n"
        "TextBlock#Bare { line-height: 2; }\n";
    th::Theme theme = Load(files);
    CHECK(theme.problems.empty());

    FakeTree tree;
    std::map<std::string, th::Value> text = {
        {"FontSize", {th::ValueKind::Length, "16"}},        {"CharacterSpacing", {th::ValueKind::Number, "0"}},
        {"LineHeight", {th::ValueKind::Length, "0"}},       {"TextAlignment", {th::ValueKind::Keyword, "Left"}},
        {"FontStyle", {th::ValueKind::Keyword, "Normal"}},  {"TextTrimming", {th::ValueKind::Keyword, "None"}},
        {"TextWrapping", {th::ValueKind::Keyword, "Wrap"}}};
    th::NodeId title = tree.Add(-1, "TextBlock", "Title", text);
    text["FontSize"].text = "12";
    th::NodeId caption = tree.Add(-1, "TextBlock", "Caption", text);
    std::map<std::string, th::Value> shown = {{"Visibility", {th::ValueKind::Visibility, "Visible"}}};
    th::NodeId ad = tree.Add(-1, "Grid", "Ad", shown);
    std::map<std::string, th::Value> bare = {{"LineHeight", {th::ValueKind::Length, "0"}}};
    tree.Add(-1, "TextBlock", "Bare", bare);  // no font size to measure against
    std::ostringstream log;
    ampify::Journal journal(log, [] { return std::string("00:00:00.000"); });
    th::ThemeEngine engine(journal);

    th::ThemeEngine::Report first = engine.Apply(theme, tree);
    CHECK(first.refused == 1);
    CHECK(log.str().find("TextBlock#Bare LineHeight") != std::string::npos);
    CHECK(tree.Shown(title, "CharacterSpacing").text == "125");  // 2 px of a 16 px font
    CHECK(tree.Shown(title, "LineHeight").text == "24");
    CHECK(tree.Shown(title, "TextAlignment").text == "Center");
    CHECK(tree.Shown(title, "FontStyle").text == "Italic");
    CHECK(tree.Shown(title, "TextTrimming").text == "CharacterEllipsis");
    CHECK(tree.Shown(title, "TextWrapping").text == "NoWrap");
    CHECK(tree.Shown(caption, "CharacterSpacing").text == "50");  // measured in the theme's 20 px, written first
    CHECK(tree.Shown(caption, "LineHeight").text == "18");
    CHECK(tree.Shown(ad, "Visibility").text == "Collapsed");

    CHECK(engine.Apply(theme, tree).applied == 0);

    tree.PointerEnter(title);
    CHECK(tree.Shown(title, "CharacterSpacing").text == "250");
    tree.PointerExit(title);
    CHECK(tree.Shown(title, "CharacterSpacing").text == "125");

    engine.Restore(tree);
    CHECK(tree.Shown(title, "CharacterSpacing").text == "0");
    CHECK(tree.Shown(title, "LineHeight").text == "0");
    CHECK(tree.Shown(title, "TextAlignment").text == "Left");
    CHECK(tree.Shown(title, "FontStyle").text == "Normal");
    CHECK(tree.Shown(title, "TextTrimming").text == "None");
    CHECK(tree.Shown(title, "TextWrapping").text == "Wrap");
    CHECK(tree.Shown(caption, "FontSize").text == "12");
    CHECK(tree.Shown(caption, "CharacterSpacing").text == "0");
    CHECK(tree.Shown(ad, "Visibility").text == "Visible");
}

TEST_CASE(Selector_RefusesBracketsNestedWithoutEnd) {
    for (const char* open : {"Grid:not(", "Grid:has("}) {
        std::string selector;
        for (int i = 0; i < 20000; i++) selector += open;
        selector += "Grid" + std::string(20000, ')');
        std::string problem;
        CHECK(!th::ParseSelector(selector, &problem));
        CHECK(problem.find("nested") != std::string::npos);

        MemoryFiles files;
        files.files["user.css"] = selector + " { width: 1px; }\nBorder { width: 2px; }\n";
        th::Theme theme = Load(files);
        CHECK(Assigned(theme, "Border", "Width") == "2");
        CHECK(!ProblemContaining(theme, "nested").empty());
    }
}

TEST_CASE(Selector_ReadsNotOnlyChildAndNthLastChild) {
    // Grid#Bar with three Grid children, the second holding a TextBlock.
    std::vector<th::NodeInfo> nodes(5);
    nodes[0] = {1, "Grid", "", "Bar", -1, 0};
    nodes[1] = {2, "Grid", "", "", 0, 1};
    nodes[2] = {3, "Grid", "", "", 0, 1};
    nodes[3] = {4, "TextBlock", "", "", 2, 2};
    nodes[4] = {5, "Grid", "", "", 0, 1};
    for (int i : {1, 2, 4}) nodes[i].siblings = 3;
    nodes[1].position = 0;
    nodes[2].position = 1;
    nodes[4].position = 2;
    nodes[3].position = 0;
    nodes[3].siblings = 1;

    CHECK(th::Matches(Sel("Grid#Bar > Grid:not(:first-child)"), nodes, 2));
    CHECK(th::Matches(Sel("Grid#Bar > Grid:not(:first-child)"), nodes, 4));
    CHECK(!th::Matches(Sel("Grid#Bar > Grid:not(:first-child)"), nodes, 1));
    CHECK(th::Matches(Sel("Grid:not(#Bar)"), nodes, 1));
    CHECK(!th::Matches(Sel("Grid:not(#Bar)"), nodes, 0));
    CHECK(th::Matches(Sel("*:not(Grid)"), nodes, 3));
    CHECK(!th::Matches(Sel("*:not(Grid)"), nodes, 1));
    CHECK(th::Matches(Sel("Grid:not(:nth-child(2))"), nodes, 4));
    CHECK(!th::Matches(Sel("Grid:not(:nth-child(2))"), nodes, 2));
    CHECK(th::Matches(Sel("Grid:nth-last-child(1)"), nodes, 4));
    CHECK(!th::Matches(Sel("Grid:nth-last-child(1)"), nodes, 2));
    CHECK(th::Matches(Sel("Grid:nth-last-child(3)"), nodes, 1));
    CHECK(th::Matches(Sel("TextBlock:only-child"), nodes, 3));
    CHECK(!th::Matches(Sel("Grid#Bar > Grid:only-child"), nodes, 1));
    CHECK(th::SpecificityOf(Sel("Grid:not(#Bar)")) > th::SpecificityOf(Sel("Grid:nth-child(2) Grid")));
    CHECK(th::SpecificityOf(Sel("Grid:only-child")) > th::SpecificityOf(Sel("Grid Grid")));

    std::string problem;
    CHECK(!th::ParseSelector("Grid:not()", &problem));
    CHECK(problem.find(":not()") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:not(:hover)", &problem));
    CHECK(problem.find(":not()") != std::string::npos);
    CHECK(!th::ParseSelector("Grid:not(Grid TextBlock)", &problem));
    CHECK(!th::ParseSelector("Grid:not(::after)", &problem));
    CHECK(!th::ParseSelector("Grid:not(:first-child", &problem));
    CHECK(!th::ParseSelector("Grid:nth-last-child(0)", &problem));
    CHECK(problem.find("counts from 1") != std::string::npos);

    th::Stylesheet sheet = th::ParseThemeStylesheet("Grid:not(.sidebar) { width: 1 }");
    CHECK(sheet.rules.empty());
    CHECK(sheet.problems.size() == 1 && sheet.problems[0].find(":not()") != std::string::npos);
}

TEST_CASE(Selector_MatchesSiblingCombinators) {
    // Page
    //   Grid#A        (index 1)
    //     TextBlock   (index 2)
    //   Grid#B        (index 3)
    //   Border#C      (index 4)
    //     TextBlock   (index 5)
    std::vector<th::NodeInfo> nodes(6);
    nodes[0] = {1, "Page", "", "", -1, 0};
    nodes[1] = {2, "Grid", "", "A", 0, 1};
    nodes[2] = {3, "TextBlock", "", "", 1, 2};
    nodes[3] = {4, "Grid", "", "B", 0, 1};
    nodes[4] = {5, "Border", "", "C", 0, 1};
    nodes[5] = {6, "TextBlock", "", "", 4, 2};
    for (int i : {1, 3, 4}) nodes[i].siblings = 3;
    nodes[1].position = 0;
    nodes[3].position = 1;
    nodes[4].position = 2;
    nodes[2].position = 0;
    nodes[5].position = 0;
    nodes[2].siblings = 1;
    nodes[5].siblings = 1;

    CHECK(th::Matches(Sel("#A + Grid"), nodes, 3));  // listed just before it is A's TextBlock: A is found above it
    CHECK(th::Matches(Sel("#A+Grid"), nodes, 3));
    CHECK(!th::Matches(Sel("#A + *"), nodes, 4));
    CHECK(!th::Matches(Sel("#C + Grid"), nodes, 3));
    CHECK(th::Matches(Sel("#A ~ Border"), nodes, 4));
    CHECK(th::Matches(Sel("#A ~ *"), nodes, 3));
    CHECK(th::Matches(Sel("#A ~ *"), nodes, 4));
    CHECK(!th::Matches(Sel("#A ~ *"), nodes, 1));
    CHECK(!th::Matches(Sel("#A ~ *"), nodes, 5));
    CHECK(th::Matches(Sel("#B + Border > TextBlock"), nodes, 5));
    CHECK(th::Matches(Sel("Page > #A ~ #C TextBlock"), nodes, 5));
    CHECK(!th::Matches(Sel("Page + *"), nodes, 1));

    std::string problem;
    CHECK(!th::ParseSelector("Grid +", &problem));
    CHECK(problem.find("\"+\" has no element after it") != std::string::npos);
    CHECK(!th::ParseSelector("~ Grid", &problem));
    CHECK(!th::ParseSelector("Grid + > TextBlock", &problem));
    CHECK(problem.find("misplaced \">\"") != std::string::npos);
}

TEST_CASE(MiniWindowLayout_IsCompactOnlyWhenTheThemeAsks) {
    using ampify::MiniWindowLayout;
    CHECK(ampify::MiniWindowLayoutOf({}) == MiniWindowLayout::Apple);
    CHECK(ampify::MiniWindowLayoutOf({{"mini-window", "compact"}}) == MiniWindowLayout::Compact);
    CHECK(ampify::MiniWindowLayoutOf({{"mini-window", " Compact "}}) == MiniWindowLayout::Compact);
    CHECK(ampify::MiniWindowLayoutOf({{"mini-window", "\"compact\""}}) == MiniWindowLayout::Compact);
    CHECK(ampify::MiniWindowLayoutOf({{"mini-window", "apple"}}) == MiniWindowLayout::Apple);
    CHECK(ampify::MiniWindowLayoutOf({{"mini-window", "compacted"}}) == MiniWindowLayout::Apple);
    CHECK(ampify::MiniWindowLayoutOf({{"panel-radius", "compact"}}) == MiniWindowLayout::Apple);
}

// A snippet's :root variables that Ampify itself reads (--panel-radius, --artwork-veil, --mini-window) reach the
// composed theme, a later snippet's over an earlier one's and both over the theme's.
TEST_CASE(Snippets_PassTheirVariablesToTheComposedTheme) {
    MemoryFiles themeFiles;
    themeFiles.files["user.css"] = ":root { --panel-radius: 12px; --gap: 8; }\n";
    th::Theme theme = Load(themeFiles);

    MemoryFiles first;
    first.files["user.css"] = ":root { --panel-radius: 0; --mini-window: apple; }\n";
    MemoryFiles second;
    second.files["user.css"] = ":root { --mini-window: compact; }\n";
    std::vector<std::shared_ptr<const th::Theme>> snippets{Shared(LoadSnippetFrom(first, "a", &theme)),
                                                           Shared(LoadSnippetFrom(second, "b", &theme))};

    th::Theme composed = th::ComposeTheme(&theme, snippets, nullptr);
    CHECK(composed.variables["panel-radius"] == "0");
    CHECK(composed.variables["mini-window"] == "compact");
    CHECK(composed.variables["gap"] == "8");
    CHECK(ampify::MiniWindowLayoutOf(composed.variables) == ampify::MiniWindowLayout::Compact);
}

// Settings > Look > Space around panels and Panel corners: they win over the theme's own numbers, and over the settings
// some themes made of them. Left to the theme, nothing changes.
TEST_CASE(Themes_TheChosenPanelShapeWinsOverTheThemes) {
    MemoryFiles files;
    files.files["user.css"] = ":root { --gap: 10; --panel-radius: var(--setting-panel-radius); }\n"
                              ".content { margin: var(--gap); corner-radius: var(--panel-radius); }\n";
    files.files["manifest.json"] = R"({"id": "t", "name": "T", "version": "1.0.0", "kind": "theme", "author": "A",
        "description": "D.", "kitApi": "1.0", "settings": [{"key": "panel-radius", "label": "R", "type": "number",
        "min": 0, "max": 40, "default": 18}]})";
    th::LoadOptions options;
    th::Theme own = th::LoadTheme("t", "C:/themes/t", files, options);
    CHECK(Assigned(own, ".content", "Margin") == "10,10,10,10");
    CHECK(Assigned(own, ".content", "CornerRadius") == "18,18,18,18");

    options.panelGap = "none";
    options.panelCorners = "rounder";
    th::Theme chosen = th::LoadTheme("t", "C:/themes/t", files, options);
    CHECK(Assigned(chosen, ".content", "Margin") == "0,0,0,0");
    CHECK(Assigned(chosen, ".content", "CornerRadius") == "24,24,24,24");
}
