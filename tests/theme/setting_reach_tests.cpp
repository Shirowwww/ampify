#include <filesystem>
#include <map>
#include <string>

#include "../../src/core/theme/builtins.hpp"
#include "../../src/core/theme/setting_reach.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace th = ampify::theme;
namespace fs = std::filesystem;
using ampify::test::ScratchDir;
using ampify::test::WriteFile;

namespace {

// A theme whose capsule settings only act with the bar away from the top and with the capsule on.
constexpr const char* kCapsuleCss = R"css(
:root {
    --capsule-width: var(--setting-capsule-width);
    --unused: var(--setting-orphan);
}
@setting bar-position != Top {
    .playbar { max-width: var(--capsule-width); }
}
@setting capsule {
    .playbar { corner-radius: var(--setting-capsule-radius); }
}
@setting tint = Warm {
    .page { opacity: 0.9; }
}
)css";

std::map<std::string, std::string> Values(std::initializer_list<std::pair<const char*, const char*>> pairs) {
    std::map<std::string, std::string> values;
    for (const auto& [key, value] : pairs) values[key] = value;
    return values;
}

// A kit with one theme copied from the repository and the settings given, one "key = value" line each.
void CopyTheme(const fs::path& kit, const std::string& id) {
    fs::create_directories(kit / "themes");
    fs::copy(fs::path(AMPIFY_SOURCE_DIR) / "themes" / id, kit / "themes" / id, fs::copy_options::recursive);
}

// A theme of someone else's, one number setting `height`, and the stylesheet given.
void WriteTheme(const fs::path& kit, const std::string& css) {
    fs::path folder = kit / "themes" / "other";
    fs::create_directories(folder);
    WriteFile(folder / "manifest.json", R"json({"id": "other", "name": "Other", "version": "1.0.0", "kind": "theme",
        "author": "Someone", "kitApi": "1.0",
        "settings": [{"key": "height", "label": "Bar height", "type": "number", "min": 48, "max": 96, "default": 72}]})json");
    WriteFile(folder / "user.css", css);
}

}  // namespace

TEST_CASE(SettingReach_WhatAmpifysOwnBarReadsCounts) {
    ScratchDir kit("setting-reach-ampify-bar");
    WriteTheme(kit, ":root { --bar-height: var(--setting-height); }\n");
    WriteFile(kit / "settings.txt", "theme.active = other\napple.playbar = bottom\n");
    CHECK(!th::ReadSettingReach(kit).theme.contains("height"));
}

TEST_CASE(SettingReach_TheSongRoomBlamesTheBarOnlyWhenMovingItHelps) {
    ScratchDir kit("setting-reach-own-bar");
    WriteTheme(kit, "@setting bar-position = Top {\n    .playbar { opacity: 0.9; }\n}\n");
    WriteFile(kit / "settings.txt", "theme.active = other\napple.playbar = top\n");
    CHECK(th::ReadSettingReach(kit).songRoom == (th::IdleReason{}));
}

TEST_CASE(SettingReach_AThemeThatOnlyRoundsItsPanelsLeavesTheGapIdle) {
    ScratchDir kit("setting-reach-panels");
    WriteTheme(kit, ".content { corner-radius: var(--panel-radius); }\n");
    WriteFile(kit / "settings.txt", "theme.active = other\n");
    const th::KitSettingReach reach = th::ReadSettingReach(kit);
    CHECK(reach.panelGap == (th::IdleReason{}));
    CHECK(!reach.panelCorners.has_value());
}

TEST_CASE(SettingReach_AVariableUsedOnlyUnderAnotherPlaceOfTheBarIsIdle) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(kCapsuleCss);
    auto top = Values({{"bar-position", "Top"}, {"capsule", "true"}, {"tint", "Cold"}});
    auto bottom = Values({{"bar-position", "Bottom"}, {"capsule", "true"}, {"tint", "Cold"}});
    CHECK(!th::SettingReaches(sheet, "capsule-width", top));
    CHECK(th::SettingReaches(sheet, "capsule-width", bottom));
}

TEST_CASE(SettingReach_AToggleBlocksTheSettingsInsideIt) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(kCapsuleCss);
    CHECK(th::SettingReaches(sheet, "capsule-radius", Values({{"bar-position", "Top"}, {"capsule", "true"}})));
    CHECK(!th::SettingReaches(sheet, "capsule-radius", Values({{"bar-position", "Top"}, {"capsule", "false"}})));
}

TEST_CASE(SettingReach_ASettingActsThroughItsOwnBlocksWhateverItsValue) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(kCapsuleCss);
    // tint = Cold has no block of its own, but switching to Warm changes the page: the setting acts.
    CHECK(th::SettingReaches(sheet, "tint", Values({{"bar-position", "Top"}, {"tint", "Cold"}})));
    CHECK(th::SettingReaches(sheet, "capsule", Values({{"bar-position", "Top"}, {"capsule", "false"}})));
}

TEST_CASE(SettingReach_AVariableNoRuleReadsIsIdleUnlessAnotherLayerReadsIt) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(kCapsuleCss);
    auto values = Values({{"bar-position", "Bottom"}});
    CHECK(!th::SettingReaches(sheet, "orphan", values));
    CHECK(th::SettingReaches(sheet, "orphan", values, {"unused"}));
}

TEST_CASE(SettingReach_WhatTheEngineReadsCounts) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(":root { --panel-radius: var(--setting-corners); }");
    CHECK(th::SettingReaches(sheet, "corners", {}));
}

TEST_CASE(SettingReach_TheKitNamesTheBarAsTheReason) {
    ScratchDir kit("setting-reach-cosy");
    CopyTheme(kit, "cosy");
    WriteFile(kit / "settings.txt", "theme.active = cosy\napple.playbar = top\n");
    th::KitSettingReach reach = th::ReadSettingReach(kit);
    CHECK(reach.theme.contains("artwork-size"));
    CHECK(reach.theme["artwork-size"] == (th::IdleReason{"bar-position", "Top"}));
    CHECK(!reach.theme.contains("panel-radius"));
    CHECK(!reach.theme.contains("flat"));
    CHECK(reach.songRoom == (th::IdleReason{"bar-position", "Top"}));
}

TEST_CASE(SettingReach_WithTheBarAtTheBottomCosysSettingsAllAct) {
    ScratchDir kit("setting-reach-cosy-bottom");
    CopyTheme(kit, "cosy");
    WriteFile(kit / "settings.txt", "theme.active = cosy\napple.playbar = bottom\n");
    th::KitSettingReach reach = th::ReadSettingReach(kit);
    CHECK(reach.theme.empty());
    CHECK(!reach.songRoom.has_value());
}

TEST_CASE(SettingReach_CupertinosPlayerWidthNeedsTheBarAwayFromTheTop) {
    ScratchDir kit("setting-reach-cupertino");
    CopyTheme(kit, "cupertino");
    WriteFile(kit / "settings.txt", "theme.active = cupertino\napple.playbar = top\n");
    th::KitSettingReach reach = th::ReadSettingReach(kit);
    CHECK(reach.theme["capsule-width"] == (th::IdleReason{"bar-position", "Top"}));
    WriteFile(kit / "settings.txt", "theme.active = cupertino\napple.playbar = centred\n");
    CHECK(!th::ReadSettingReach(kit).theme.contains("capsule-width"));
}

TEST_CASE(SettingReach_WithNoThemeTheSongRoomFollowsAmpifysBar) {
    ScratchDir kit("setting-reach-none");
    WriteFile(kit / "settings.txt", "apple.playbar = top\n");
    CHECK(th::ReadSettingReach(kit).songRoom == (th::IdleReason{"bar-position", "Top"}));
    WriteFile(kit / "settings.txt", "apple.playbar = bottom\n");
    CHECK(!th::ReadSettingReach(kit).songRoom.has_value());
}

// Every setting of Ampify's own themes acts with the place each starts on: none is greyed out on a fresh install.
TEST_CASE(SettingReach_AmpifysThemesActOnTheirOwnPlace) {
    for (const char* id : {"artwork", "cinema", "cosy", "cupertino", "fluent", "glass", "greenroom", "palettes"}) {
        ScratchDir kit(std::string("setting-reach-") + id);
        CopyTheme(kit, id);
        WriteFile(kit / "settings.txt", std::string("theme.active = ") + id + "\n");
        th::KitSettingReach reach = th::ReadSettingReach(kit);
        for (const auto& [key, reason] : reach.theme) {
            ampify::test::ReportFailure(__FILE__, __LINE__,
                                        std::string(id) + ": " + key + " idle by " + reason.key + " = " + reason.value);
        }
    }
}
