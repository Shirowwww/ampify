// The highlights of a release (src/core/kit/release_screen.hpp): the texts of a language, the pictures, and the files
// that show none.

#include "../../src/core/kit/release_screen.hpp"
#include "../test.hpp"

using ampify::ParseReleaseScreen;
using ampify::ReleaseScene;
using ampify::ReleaseTarget;

TEST_CASE(HighlightsReadInTheirLanguageAndInEnglishWhereItIsMissing) {
    constexpr const char* kFile = R"({"version":"1.2.0","highlights":[
        {"title":{"en":"Rest","fr":"Repos"},"text":{"en":"Less work"},"opens":"settings",
         "scene":{"kind":"number","from":70,"to":2,"unit":{"en":"%","fr":" %"}}}]})";

    auto screen = ParseReleaseScreen(kFile, "fr");

    REQUIRE(screen.has_value() && screen->highlights.size() == 1);
    const ampify::ReleaseHighlight& only = screen->highlights[0];
    CHECK(screen->version == "1.2.0");
    CHECK(only.title == "Repos");
    CHECK(only.text == "Less work");
    CHECK(only.opens == ReleaseTarget::Settings);
    CHECK(only.scene.kind == ReleaseScene::Kind::Number);
    CHECK(only.scene.from == 70 && only.scene.to == 2);
    CHECK(only.scene.unit == " %");
}

TEST_CASE(APictureThatCannotBeDrawnLeavesTheCover) {
    auto kindOf = [](const std::string& scene) {
        auto screen = ParseReleaseScreen(R"({"version":"1.0.0","highlights":[{"title":"One","scene":)" + scene + "}]}", "en");
        return screen ? screen->highlights[0].scene.kind : ReleaseScene::Kind::Card;
    };

    CHECK(kindOf(R"({"kind":"film"})") == ReleaseScene::Kind::Cover);
    CHECK(kindOf(R"({"kind":"icon"})") == ReleaseScene::Kind::Cover);
    CHECK(kindOf(R"({"kind":"icon","glyph":"E8D6"})") == ReleaseScene::Kind::Icon);
    CHECK(kindOf(R"({"kind":"looks"})") == ReleaseScene::Kind::Looks);
    CHECK(kindOf(R"({"kind":"bars"})") == ReleaseScene::Kind::Bars);
}

TEST_CASE(AFileWithoutHighlightsShowsNoScreen) {
    CHECK(!ParseReleaseScreen("", "en"));
    CHECK(!ParseReleaseScreen("[1]", "en"));
    CHECK(!ParseReleaseScreen(R"({"version":"1.0.0","highlights":[]})", "en"));
    CHECK(!ParseReleaseScreen(R"({"highlights":[{"title":"One"}]})", "en"));
}
