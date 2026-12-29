#include <optional>

#include "../../src/core/ui/panel_radius.hpp"
#include "../test.hpp"

using namespace ampify;

TEST_CASE(PanelBackground_OneColourServesBothModes) {
    const PanelBackground both = PanelBackgroundOf({{"popup-background", "#210d10"}});
    CHECK(both.light == theme::ParseColor("#210d10"));
    CHECK(both.dark == both.light);
}

TEST_CASE(PanelBackground_LightDarkNamesAModeAlone) {
    // Before the first song the artwork's colour has no value: both modes are left to the theme's menus.
    const PanelBackground dark = PanelBackgroundOf({{"popup-background", "light-dark(none, #210d10)"}});
    CHECK(!dark.light);
    CHECK(dark.dark == theme::ParseColor("#210d10"));
    CHECK(PanelBackgroundOf({{"popup-background", "light-dark(none, none)"}}) == PanelBackground{});
    CHECK(PanelBackgroundOf({}) == PanelBackground{});
    CHECK(PanelBackgroundOf({{"popup-background", "light-dark("}}) == PanelBackground{});
}

TEST_CASE(PanelBackground_TakesTheNamesOfTheThemesPalette) {
    theme::Palette palette;
    palette.Define("card", *theme::ParseColor("#2A2530"));
    CHECK(PanelBackgroundOf({{"popup-background", "$card"}}, palette).dark == theme::ParseColor("#2A2530"));
    const PanelBackground light = PanelBackgroundOf({{"popup-background", "light-dark($Card, none)"}}, palette);
    CHECK(light.light == theme::ParseColor("#2A2530") && !light.dark);
    CHECK(PanelBackgroundOf({{"popup-background", "$missing"}}, palette) == PanelBackground{});
}

TEST_CASE(PanelBackground_IsReadBackAsPublished) {
    PublishPanelBackground(PanelBackgroundOf({{"popup-background", "light-dark(#80F0E6C8, #210d10)"}}));
    CHECK(PublishedPanelBackground(false) == theme::ParseColor("#80F0E6C8"));
    CHECK(PublishedPanelBackground(true) == theme::ParseColor("#210d10"));
    PublishPanelBackground({});
    CHECK(!PublishedPanelBackground(false) && !PublishedPanelBackground(true));
}
