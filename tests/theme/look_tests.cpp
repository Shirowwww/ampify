#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "../../src/core/base/settings_catalog.hpp"
#include "../../src/core/theme/first_looks.hpp"
#include "../../src/core/theme/look.hpp"
#include "../../src/core/theme/look_changes.hpp"
#include "../../src/core/theme/theme.hpp"
#include "../../src/core/theme/files.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace th = ampify::theme;
namespace fs = std::filesystem;
using ampify::Settings;
using ampify::test::ScratchDir;

namespace {

void CopyThemes(const fs::path& kit) {
    fs::create_directories(kit / "themes");
    for (const fs::directory_entry& entry : fs::directory_iterator(fs::path(AMPIFY_SOURCE_DIR) / "themes")) {
        if (fs::exists(entry.path() / "manifest.json")) {
            fs::copy(entry.path(), kit / "themes" / entry.path().filename(), fs::copy_options::recursive);
        }
    }
}

Settings With(const th::SettingsChange& change) {
    Settings settings;
    th::Apply(settings, change);
    return settings;
}

std::vector<th::LookIdea> Ideas(const fs::path& kit, const Settings& settings) {
    th::LookReader reader(kit, true);
    return th::LookIdeas(reader, settings, 3);
}

std::string Hex(th::Argb color) { return th::ToXamlColor(color); }

bool Inside(const th::SceneBox& box, double width, double height) {
    return box.x >= 0 && box.y >= 0 && box.width > 0 && box.height > 0 && box.x + box.width <= width + 0.01 &&
           box.y + box.height <= height + 0.01;
}

bool Overlap(const th::SceneBox& a, const th::SceneBox& b) {
    return a.x + a.width > b.x + 0.01 && b.x + b.width > a.x + 0.01 && a.y + a.height > b.y + 0.01 &&
           b.y + b.height > a.y + 0.01;
}

}  // namespace

TEST_CASE(Look_AThemesOwnColoursAndShapeAreReadWithoutApplyingIt) {
    ScratchDir kit("look-theme");
    CopyThemes(kit);
    const th::Look look = th::ReadLook(kit, With(th::ThemeChange({}, "cupertino")), true);
    CHECK(look.dark);
    CHECK(Hex(look.window) == "#FF1E1E1E");
    CHECK(Hex(look.page) == "#FF1E1E1E");  // its pages lie straight on the window
    CHECK(look.sidebar != look.page);       // and its sidebar is a glass over it
    CHECK(Hex(look.accent) == "#FFFA2D48");
    CHECK(look.place == th::BarPlace::Bottom);
    CHECK(look.corner == 16);
    CHECK(look.barCorner == 34);
    CHECK(look.barShare < 0.8);  // a capsule, not a bar from side to side
    const th::Look light = th::ReadLook(kit, With(th::ThemeChange({}, "cupertino", "Light")), true);
    CHECK(!light.dark);
    CHECK(Hex(light.window) == "#FFFFFFFF");
}

TEST_CASE(Look_EveryThemeOfTheRepositoryDrawsReadableTextsAndDistinctPlaces) {
    ScratchDir kit("look-all");
    CopyThemes(kit);
    int seen = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(kit / fs::path("themes"))) {
        th::FolderFiles files(entry.path());
        for (const std::string& scheme : th::ReadSchemes(files)) {
            const th::Look look = th::ReadLook(kit, With(th::ThemeChange({}, entry.path().filename().string(), scheme)), true);
            CHECK(look.window.a == 255 && look.page.a == 255 && look.sidebar.a == 255 && look.bar.a == 255);
            CHECK(th::ContrastRatio(look.text, look.page) >= 4.5);
            CHECK(th::ContrastRatio(look.muted, look.page) >= 4.5);
            CHECK(look.accent != look.page);
            const th::SceneBoxes boxes = th::PlaceScene(look, 352, 220, 4);
            CHECK(Inside(boxes.sidebar, 352, 220) && Inside(boxes.page, 352, 220) && Inside(boxes.bar, 352, 220));
            CHECK(!Overlap(boxes.sidebar, boxes.page) && !Overlap(boxes.bar, boxes.page));
            seen++;
        }
    }
    CHECK(seen > 8);
}

// Glass was drawn with its dark panes in the light mode, in the panel of the first start too.
TEST_CASE(Look_ALightSchemeDrawsLightPanelsAndADarkOneDarkPanels) {
    ScratchDir kit("look-modes");
    CopyThemes(kit);
    int light = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(kit / fs::path("themes"))) {
        const std::string id = entry.path().filename().string();
        th::FolderFiles files(entry.path());
        for (const std::string& scheme : th::ReadSchemes(files)) {
            const th::Look look = th::ReadLook(kit, With(th::ThemeChange({}, id, scheme)), true);
            for (th::Argb surface : {look.window, look.page, look.sidebar, look.bar}) {
                const bool dark = th::RelativeLuminance(surface) < th::kDarkBelowLuminance;
                if (dark != look.dark) std::cerr << id << ' ' << scheme << ": " << Hex(surface) << '\n';
                CHECK(dark == look.dark);
            }
            light += look.dark ? 0 : 1;
        }
    }
    CHECK(light >= 5);  // Cosy, Cupertino, Fluent, Glass and Palettes have one
}

// One refresh reads a theme once per look; the next one sees what was edited meanwhile.
TEST_CASE(Look_AReaderReadsEachLookOnceAndANewOneSeesTheEditedFile) {
    ScratchDir kit("look-reader");
    const fs::path folder = kit / fs::path("themes") / "mine";
    fs::create_directories(folder);
    std::ofstream(folder / "colors.ini") << "[Base]\nmain = 102030\n";
    const Settings settings = With(th::ThemeChange({}, "mine"));
    th::LookReader reader(kit, true);
    CHECK(Hex(reader.Read(settings).window) == "#FF102030");
    std::ofstream(folder / "colors.ini") << "[Base]\nmain = 405060\n";
    CHECK(Hex(reader.Read(settings).window) == "#FF102030");
    CHECK(Hex(th::LookReader(kit, true).Read(settings).window) == "#FF405060");
    // Another choice is another look, the folded sidebar included.
    Settings changed = settings;
    th::Apply(changed, {{ampify::kPanelGapKey, "large"}, {ampify::kSidebarKey, "hover"}});
    CHECK(reader.Read(changed).gap == 20);
    CHECK(reader.Read(changed).foldedSidebar);
    CHECK(!reader.Read(settings).foldedSidebar);
}

TEST_CASE(Look_TheUsersOwnChoicesWinOverTheThemes) {
    ScratchDir kit("look-choices");
    CopyThemes(kit);
    Settings settings = With(th::ThemeChange({}, "greenroom"));
    th::Apply(settings, {{ampify::kPanelGapKey, "large"}, {ampify::kPanelCornersKey, "square"}, {ampify::kPlaybarKey, "top"},
                         {ampify::kSidebarKey, "hover"}, {ampify::kThemeAccentKey, "0A84FF"}});
    const th::Look look = th::ReadLook(kit, settings, true);
    CHECK(look.gap == 20);
    CHECK(look.corner == 0);
    CHECK(look.place == th::BarPlace::Top);
    CHECK(look.foldedSidebar);
    CHECK(Hex(look.accent) == "#FF0A84FF");
}

TEST_CASE(Look_WithoutAThemeAppleMusicFollowsWindows) {
    ScratchDir kit("look-none");
    Settings settings;
    CHECK(th::ReadLook(kit, settings, true).dark);
    CHECK(!th::ReadLook(kit, settings, false).dark);
    CHECK(th::ReadLook(kit, settings, true).gap == 0);
    CHECK(Hex(th::ReadLook(kit, settings, true).accent) == "#FF0091FF");
    CHECK(Hex(th::ReadLook(kit, settings, false).accent) == "#FF0088FF");
    settings.Set(ampify::kThemeAccentKey, "artwork");
    CHECK(th::ReadLook(kit, settings, true).accent == th::kSceneCover[0]);
    settings.Set(ampify::kPlaybarKey, "bottom");
    CHECK(th::ReadLook(kit, settings, true).place == th::BarPlace::Bottom);
    // A theme folder taken away since: Apple's look, not an empty drawing.
    settings.Set(ampify::kThemeActiveKey, "gone");
    CHECK(th::ReadLook(kit, settings, true).window.a == 255);
}

TEST_CASE(Look_AChangeIsWrittenThenGivenBack) {
    Settings settings;
    settings.Set(ampify::kThemeActiveKey, "cosy");
    settings.Set(ampify::kThemeSchemeKey, "Linen");
    const th::SettingsChange change = th::ThemeChange(settings, "glass");
    const th::SettingsChange back = th::Reverse(settings, change);
    CHECK(th::Changes(settings, change));
    th::Apply(settings, change);
    CHECK(settings.GetString(ampify::kThemeActiveKey, "") == "glass");
    CHECK(!settings.Get(ampify::kThemeSchemeKey));  // cosy's scheme does not follow
    CHECK(!th::Changes(settings, change));
    th::Apply(settings, back);
    CHECK(settings.GetString(ampify::kThemeActiveKey, "") == "cosy");
    CHECK(settings.GetString(ampify::kThemeSchemeKey, "") == "Linen");
    settings.Set(ampify::kThemeSchemeKey, "auto");
    CHECK(!th::ThemeChange(settings, "glass").contains(ampify::kThemeSchemeKey));  // "auto" holds for any theme
}

TEST_CASE(LookChanges_TwoQuickChoicesAreWrittenTogetherAndUndoneOneByOne) {
    Settings file = With({{ampify::kPlaybarKey, "top"}});
    th::LookChanges changes;
    auto now = [&] {
        Settings settings = file;
        th::Apply(settings, changes.Waiting());
        return settings;
    };
    changes.Choose(now(), {{ampify::kPlaybarKey, "bottom"}});
    changes.Choose(now(), {{ampify::kPlaybarKey, "centred"}, {ampify::kThemeAccentKey, "BF5AF2"}});
    th::Apply(file, changes.Take());
    CHECK(changes.Waiting().empty());
    CHECK(file.GetString(ampify::kPlaybarKey, "") == "centred");
    changes.Undo();
    CHECK(now().GetString(ampify::kPlaybarKey, "") == "bottom");
    CHECK(!now().Get(ampify::kThemeAccentKey));
    changes.Undo();
    CHECK(now().GetString(ampify::kPlaybarKey, "") == "top");
    CHECK(!changes.CanUndo());
}

// Undo stayed lit for a choice that settings.txt never took, and an Undo that failed was lost.
TEST_CASE(LookChanges_AFailedWriteLeavesUndoAsItWas) {
    Settings file;
    th::LookChanges changes;
    changes.Choose(file, {{ampify::kPlaybarKey, "bottom"}});
    changes.Take();
    changes.Failed();
    CHECK(!changes.CanUndo());
    changes.Choose(file, {{ampify::kPlaybarKey, "bottom"}});
    th::Apply(file, changes.Take());
    changes.Undo();
    changes.Take();
    changes.Failed();
    CHECK(changes.CanUndo());
    changes.Undo();
    CHECK((changes.Waiting() == th::SettingsChange{{ampify::kPlaybarKey, std::nullopt}}));
}

// Undo, or a choice whose page closed before it was written, went over a theme taken in the Marketplace since.
TEST_CASE(LookChanges_AChangeMadeElsewhereIsLeftAlone) {
    Settings file = With({{ampify::kPlaybarKey, "top"}});
    th::LookChanges changes;
    changes.Choose(file, {{ampify::kPlaybarKey, "bottom"}});
    changes.Follow(file);
    CHECK(!changes.Waiting().empty());
    const th::SettingsChange taken = changes.Take();
    th::Apply(file, taken);
    changes.Wrote(taken);
    file.Set(std::string(ampify::kThemeAccentKey), "BF5AF2");  // not one of the settings chosen here
    changes.Follow(file);
    CHECK(changes.CanUndo());
    file.Set(std::string(ampify::kPlaybarKey), "centred");
    changes.Follow(file);
    CHECK(!changes.CanUndo());

    changes.Choose(file, {{ampify::kPlaybarKey, "bottom"}});
    file.Set(std::string(ampify::kPlaybarKey), "top");
    changes.Follow(file);
    CHECK(changes.Waiting().empty());

    // The next choice is one of its own: it was dropped with the old ones.
    changes.Choose(file, {{ampify::kPlaybarKey, "bottom"}});
    changes.Follow(file);
    CHECK((changes.Take() == th::SettingsChange{{ampify::kPlaybarKey, "bottom"}}));
}

TEST_CASE(Look_APaintedColourIsReadOutOfAnyValue) {
    const th::Argb black{255, 0, 0, 0};
    CHECK(th::PaintedColour("#FF102030", black) == (th::Argb{255, 0x10, 0x20, 0x30}));
    CHECK(th::PaintedColour("acrylic(#FFFFFFFF, 0.5)", black) == (th::Argb{255, 128, 128, 128}));
    CHECK(th::PaintedColour("liquid-glass(#FFFFFFFF, 0.5, 12px, 1.8, 20)", black) == (th::Argb{255, 128, 128, 128}));
    CHECK(th::PaintedColour("linear-gradient(135deg, #FF102030 0%, #FF405060 100%)", black) == (th::Argb{255, 0x10, 0x20, 0x30}));
    CHECK(th::PaintedColour("#80FFFFFF", black) == (th::Argb{255, 128, 128, 128}));
    CHECK(!th::PaintedColour("transparent", black));
    CHECK(!th::PaintedColour("artwork cover", black));
    CHECK(!th::PaintedColour("#", black));
}

TEST_CASE(Look_TheSceneMovesFromOneLookToTheNextWithoutAJump) {
    ScratchDir kit("look-between");
    CopyThemes(kit);
    const th::Look from = th::ReadLook(kit, With(th::ThemeChange({}, "cinema")), true);
    const th::Look to = th::ReadLook(kit, With(th::ThemeChange({}, "cosy", "Linen")), true);
    CHECK(th::Between(from, to, 0).window == from.window);
    CHECK(th::Between(from, to, 1) == to);
    const th::SceneBoxes a = th::PlaceScene(from, 352, 220, 4);
    const th::SceneBoxes b = th::PlaceScene(to, 352, 220, 4);
    double last = a.bar.width;
    for (int step = 0; step <= 10; step++) {
        const double width = th::Between(a, b, step / 10.0).bar.width;
        CHECK(std::abs(width - last) <= std::abs(b.bar.width - a.bar.width) / 10 + 0.01);
        last = width;
    }
    CHECK(th::Between(a, b, 1).page == b.page);
}

TEST_CASE(Look_TheIdeasAllChangeWhatIsOnScreen) {
    ScratchDir kit("look-ideas");
    CopyThemes(kit);
    for (const char* id : {"", "cupertino", "fluent", "palettes", "greenroom"}) {
        const Settings settings = With(th::ThemeChange({}, id));
        const th::Look now = th::ReadLook(kit, settings, true);
        const std::vector<th::LookIdea> ideas = Ideas(kit, settings);
        CHECK(ideas.size() == 3);
        for (const th::LookIdea& idea : ideas) {
            Settings changed = settings;
            th::Apply(changed, idea.change);
            CHECK(th::ReadLook(kit, changed, true) != now);
        }
    }
    // The bar at the bottom already: not proposed again.
    const Settings bottom = With({{ampify::kThemeActiveKey, "cupertino"}, {ampify::kPlaybarKey, "bottom"}});
    CHECK(Ideas(kit, bottom).front().textKey == "idea.barTop");
}

namespace {

// The row of first_looks.cpp for a look, to copy there when a theme changed.
std::string RowOf(const th::Look& look) {
    std::string row = std::string("Row(") + (look.dark ? "true" : "false") + ", {";
    for (th::Argb color : {look.window, look.page, look.sidebar, look.bar, look.card, look.text, look.muted, look.accent}) {
        row += "0x" + Hex(color).substr(3) + ", ";
    }
    row.resize(row.size() - 2);
    const char* places[] = {"Top", "Bottom", "Centred"};
    std::ostringstream sizes;
    sizes << "}, {" << look.gap << ", " << look.corner << ", " << look.barCorner << ", " << look.barShare << "}, BarPlace::"
          << places[static_cast<int>(look.place)] << ")";
    return row + sizes.str();
}

bool Alike(const th::Look& a, const th::Look& b) { return RowOf(a) == RowOf(b); }

}  // namespace

TEST_CASE(FirstLooks_ShowWhatTheThemesFilesGive) {
    ScratchDir kit("first-looks");
    CopyThemes(kit);
    for (const th::FirstLook& first : th::FirstLooks()) {
        for (bool systemDark : {true, false}) {
            const th::Look real = th::ReadLook(kit, With(th::FirstLookChange({}, first, systemDark)), systemDark);
            const bool same = Alike(real, first.For(systemDark));
            if (!same) std::cerr << "first_looks.cpp, " << first.theme << (systemDark ? " dark: " : " light: ") << RowOf(real) << '\n';
            CHECK(same);
        }
    }
}
