// The highlights of a release (src/core/kit/release_screen.hpp): the texts of a language, the pictures, the releases a
// person skipped, and the releases that bring none.

#include "../../src/core/kit/release_screen.hpp"
#include "../test.hpp"

using ampify::ReadReleaseScreen;
using ampify::ReleaseScene;
using ampify::ReleaseScreen;
using ampify::ReleaseTarget;

namespace {

std::string TitlesOf(const ReleaseScreen& screen) {
    std::string titles;
    for (const ampify::ReleaseHighlight& highlight : screen.highlights) titles += highlight.title + "|";
    return titles;
}

constexpr const char* kThreeReleases = R"({"releases":[
    {"version":"2.1.0","highlights":[{"title":"Later"}]},
    {"version":"2.0.2","highlights":[{"title":"Small"}]},
    {"version":"2.0.0","highlights":[{"title":"Large"},{"title":"Wide"}]}]})";

}  // namespace

TEST_CASE(HighlightsReadInTheirLanguageAndInEnglishWhereItIsMissing) {
    constexpr const char* kFile = R"({"releases":[{"version":"1.2.0","highlights":[
        {"title":{"en":"Rest","fr":"Repos"},"text":{"en":"Less work"},"opens":"settings",
         "scene":{"kind":"number","from":70,"to":2,"unit":{"en":"%","fr":" %"}}}]}]})";

    ReleaseScreen screen = ReadReleaseScreen(kFile, "fr", "1.1.0", "1.2.0");

    REQUIRE(screen.highlights.size() == 1);
    const ampify::ReleaseHighlight& only = screen.highlights[0];
    CHECK(screen.version == "1.2.0");
    CHECK(only.title == "Repos");
    CHECK(only.text == "Less work");
    CHECK(only.opens == ReleaseTarget::Settings);
    CHECK(only.scene.kind == ReleaseScene::Kind::Number);
    CHECK(only.scene.from == 70 && only.scene.to == 2);
    CHECK(only.scene.unit == " %");
}

TEST_CASE(APictureThatCannotBeDrawnLeavesTheCover) {
    auto kindOf = [](const std::string& scene) {
        ReleaseScreen screen = ReadReleaseScreen(
            R"({"releases":[{"version":"1.0.0","highlights":[{"title":"One","scene":)" + scene + "}]}]}", "en", "", "1.0.0");
        return screen.highlights.empty() ? ReleaseScene::Kind::Card : screen.highlights[0].scene.kind;
    };

    CHECK(kindOf(R"({"kind":"film"})") == ReleaseScene::Kind::Cover);
    CHECK(kindOf(R"({"kind":"icon"})") == ReleaseScene::Kind::Cover);
    CHECK(kindOf(R"({"kind":"icon","glyph":"E8D6"})") == ReleaseScene::Kind::Icon);
    CHECK(kindOf(R"({"kind":"looks"})") == ReleaseScene::Kind::Looks);
    CHECK(kindOf(R"({"kind":"bars"})") == ReleaseScene::Kind::Bars);
}

TEST_CASE(ThePanelGathersTheHighlightsOfTheReleasesSkipped) {
    CHECK(TitlesOf(ReadReleaseScreen(kThreeReleases, "en", "1.9.8", "2.0.2")) == "Small|Large|Wide|");
    CHECK(TitlesOf(ReadReleaseScreen(kThreeReleases, "en", "2.0.1", "2.0.2")) == "Small|");
    CHECK(TitlesOf(ReadReleaseScreen(kThreeReleases, "en", "2.0.2", "2.1.0")) == "Later|");
}

TEST_CASE(AFreshInstallSeesTheHighlightsOfItsOwnRelease) {
    CHECK(TitlesOf(ReadReleaseScreen(kThreeReleases, "en", "", "2.0.2")) == "Small|");
}

TEST_CASE(AReleaseWithoutHighlightsKeepsItsPanelWithItsNumberAlone) {
    for (const char* file : {"", "[1]", R"({"releases":[]})", R"({"releases":[{"version":"2.0.3","highlights":[]}]})",
                             R"({"releases":[{"highlights":[{"title":"One"}]}]})", kThreeReleases}) {
        ReleaseScreen screen = ReadReleaseScreen(file, "en", "2.0.2", "2.0.3");

        CHECK(screen.version == "2.0.3");
        CHECK(screen.highlights.empty());
    }
}

TEST_CASE(ThePanelHoldsNoMoreThanItsHighlights) {
    std::string many;
    for (int at = 0; at < 12; at++) many += (at ? "," : "") + std::string(R"({"title":"T"})");

    ReleaseScreen screen = ReadReleaseScreen(R"({"releases":[{"version":"1.0.0","highlights":[)" + many + "]}]}", "en", "", "1.0.0");

    CHECK(screen.highlights.size() == ampify::kMostHighlights);
}

TEST_CASE(TheNewestReleaseOfAFileIsTheOneTriedBeforeItIsOut) {
    CHECK(ampify::NewestReleaseIn(kThreeReleases) == "2.1.0");
    CHECK(ampify::NewestReleaseIn("[1]").empty());
}
