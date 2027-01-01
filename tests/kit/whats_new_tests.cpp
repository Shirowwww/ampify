// What is new after an update (src/core/kit/whats_new.hpp): the release bookkeeping of state.txt, the panel's text read
// from a changelog section, the settings marked new and the Marketplace's new elements.

#include <string>
#include <vector>

#include "../../src/core/base/settings.hpp"
#include "../../src/core/base/settings_catalog.hpp"
#include "../../src/core/ui/ui_model.hpp"
#include "../../src/core/kit/whats_new.hpp"
#include "release_facts.hpp"
#include "release_notes.hpp"
#include "../test.hpp"

namespace {

using ampify::NoteBlock;
using ampify::Settings;

Settings StateWith(std::initializer_list<std::pair<const char*, const char*>> values) {
    Settings state;
    for (const auto& [key, value] : values) state.Set(key, value);
    return state;
}

}  // namespace

TEST_CASE(AnUpdateRecordsTheReleaseRunBeforeAndDuesThePanel) {
    Settings state = StateWith({{ampify::kRanVersionKey, "1.6.10"}, {ampify::kSettingsSeenKey, "apple.sidebar"}});

    CHECK(ampify::NoteReleaseStart(state, "1.7.0"));

    CHECK(state.GetString(ampify::kPreviousVersionKey, "") == "1.6.10");
    CHECK(state.GetString(ampify::kRanVersionKey, "") == "1.7.0");
    CHECK(!state.Get(ampify::kSettingsSeenKey));
    CHECK(ampify::ReleaseNotesDue(state, "1.7.0"));
}

TEST_CASE(AnUpdateFromAReleaseWithoutTheKeyReadsTheElementsUpdate) {
    Settings state = StateWith({{ampify::kElementsUpdatedKey, "1.6.10"}});

    CHECK(ampify::NoteReleaseStart(state, "1.7.0"));

    CHECK(state.GetString(ampify::kPreviousVersionKey, "") == "1.6.10");
    CHECK(ampify::ReleaseNotesDue(state, "1.7.0"));
}

TEST_CASE(AFreshInstallShowsNoPanel) {
    Settings state;

    CHECK(ampify::NoteReleaseStart(state, "1.7.0"));

    CHECK(state.GetString(ampify::kPreviousVersionKey, "x").empty());
    CHECK(!ampify::ReleaseNotesDue(state, "1.7.0"));
}

TEST_CASE(ALaterStartOfTheSameReleaseChangesNothing) {
    Settings state = StateWith({{ampify::kRanVersionKey, "1.7.0"}, {ampify::kPreviousVersionKey, "1.6.10"}});

    CHECK(!ampify::NoteReleaseStart(state, "1.7.0"));
    CHECK(state.GetString(ampify::kPreviousVersionKey, "") == "1.6.10");
}

TEST_CASE(ThePanelStaysDueAtEachStartUntilItWasShown) {
    Settings state = StateWith({{ampify::kRanVersionKey, "1.6.10"}, {ampify::kNotesShownKey, "1.6.10"}});

    ampify::NoteReleaseStart(state, "1.7.0");
    CHECK(ampify::ReleaseNotesDue(state, "1.7.0"));
    ampify::NoteReleaseStart(state, "1.7.0");  // Apple Music had closed before its window came
    CHECK(ampify::ReleaseNotesDue(state, "1.7.0"));

    ampify::MarkReleaseNotesShown(state, "1.7.0");
    CHECK(!ampify::ReleaseNotesDue(state, "1.7.0"));
}

TEST_CASE(ThePanelShowsOncePerReleaseAndNeverAfterADowngrade) {
    Settings shown = StateWith({{ampify::kPreviousVersionKey, "1.6.10"}, {ampify::kNotesShownKey, "1.7.0"}});
    Settings older = StateWith({{ampify::kPreviousVersionKey, "1.8.0"}});

    CHECK(!ampify::ReleaseNotesDue(shown, "1.7.0"));
    CHECK(!ampify::ReleaseNotesDue(older, "1.7.0"));
}

TEST_CASE(SomethingIsNewWhenItCameAfterTheReleaseRunBefore) {
    CHECK(ampify::IsNewSince("1.7.0", "1.6.10", "1.7.0"));
    CHECK(ampify::IsNewSince("1.6.10", "1.6.9", "1.7.0"));
    CHECK(!ampify::IsNewSince("1.6.10", "1.6.10", "1.7.0"));
    CHECK(!ampify::IsNewSince("1.8.0", "1.6.10", "1.7.0"));
    CHECK(!ampify::IsNewSince("1.7.0", "", "1.7.0"));
    CHECK(!ampify::IsNewSince("", "1.6.10", "1.7.0"));
}

TEST_CASE(ANewSettingLosesItsMarkOnceSeen) {
    const ampify::KitSetting* row = ampify::FindKitSetting(ampify::kLibraryStatusKey);
    REQUIRE(row && !row->since.empty());
    Settings state = StateWith({{ampify::kPreviousVersionKey, "1.6.8"}});

    CHECK(ampify::IsNewSetting(state, ampify::kLibraryStatusKey, "1.7.0"));
    CHECK(!ampify::IsNewSetting(state, ampify::kSidebarKey, "1.7.0"));  // no release of its own
    ampify::MarkSettingSeen(state, ampify::kLibraryStatusKey);
    ampify::MarkSettingSeen(state, ampify::kLibraryStatusKey);

    CHECK(!ampify::IsNewSetting(state, ampify::kLibraryStatusKey, "1.7.0"));
    CHECK(state.GetString(ampify::kSettingsSeenKey, "") == ampify::kLibraryStatusKey);
}

TEST_CASE(EverySettingReleaseIsAVersionNotAfterThisOne) {
    for (const ampify::KitSetting& row : ampify::FixedKitSettings()) {
        if (row.since.empty()) continue;
        CHECK(ampify::IsNewSince(row.since, "0.0.1", ampify::kKitVersion));
    }
}

TEST_CASE(AChangelogSectionReadsAsHeadingsParagraphsAndItems) {
    constexpr const char* kSection =
        "AutoMix mixes and the `song` can be dragged.\n"
        "Second line of the summary.\n"
        "\n"
        "### Extensions\n"
        "\n"
        "- AutoMix: on some PCs, the **second** player\n"
        "  slid away (#15).\n"
        "- See [the guide](https://example.org/guide) first.\n";

    std::vector<NoteBlock> blocks = ampify::ParseReleaseNotes(kSection);

    REQUIRE(blocks.size() == 4);
    CHECK(blocks[0].kind == NoteBlock::Kind::Paragraph);
    CHECK(blocks[0].text == "AutoMix mixes and the song can be dragged. Second line of the summary.");
    CHECK(blocks[1].kind == NoteBlock::Kind::Heading && blocks[1].text == "Extensions");
    CHECK(blocks[2].kind == NoteBlock::Kind::Bullet);
    CHECK(blocks[2].text == "AutoMix: on some PCs, the second player slid away (#15).");
    CHECK(blocks[3].text == "See the guide first.");
}

TEST_CASE(AListItemReadsAsWhatItSaysFirstThenItsDetails) {
    auto parts = [](std::string item) {
        const std::vector<NoteBlock> blocks = ampify::ParseReleaseNotes("- " + item);
        return blocks.size() == 1 ? blocks[0].lead + "|" + blocks[0].rest : std::string("not one block");
    };

    CHECK(parts("Resets can be undone.") == "Resets can be undone|");
    CHECK(parts("It is faster. It was slow\n  before. Twice.") == "It is faster|It was slow before. Twice.");
    CHECK(parts("AutoMix: on some PCs, it slid (#15).") == "AutoMix|On some PCs, it slid.");
    CHECK(parts("Covers move (#8, #9): a heavy one is lighter.") == "Covers move|A heavy one is lighter.");
    CHECK(parts("Use `content: fluid(...)` anywhere. Its **options** follow.") ==
          "Use `content: fluid(...)` anywhere|Its options follow.");
    CHECK(parts("The pack (new: two sounds. Three later) is out. Try it.") == "The pack (new: two sounds. Three later) is out|Try it.");
    CHECK(parts("Works with vs. without it.") == "Works with vs. without it|");
    CHECK(parts("An item (#nothing) stays.") == "An item (#nothing) stays|");
}

TEST_CASE(AReleaseHeadingReadsAsItsVersionAndItsDate) {
    std::vector<NoteBlock> blocks = ampify::ParseReleaseNotes("## 1.9.9 (2026-12-29)\n\n- Nine.\n\n## 1.9.8\n\n- Eight.\n");

    REQUIRE(blocks.size() == 4);
    CHECK(blocks[0].lead == "1.9.9" && blocks[0].rest == "2026-12-29");
    CHECK(blocks[2].lead == "1.9.8" && blocks[2].rest.empty());
}

TEST_CASE(TheNotesCoverEveryReleaseSkipped) {
    constexpr std::string_view kChangelog =
        "## 1.9.9 (2026-12-29)\n\n- Nine.\n\n## 1.9.8 (2026-12-28)\n\n- Eight.\n\n## 1.9.7 (2026-12-27)\n\n- Seven.\n";
    auto texts = [&](std::string_view previous) {
        std::string joined;
        for (const NoteBlock& block : ampify::ParseReleaseNotes(ampify::NotesSince(kChangelog, previous))) joined += block.text + "|";
        return joined;
    };

    CHECK(texts("1.9.7") == "1.9.9 (2026-12-29)|Nine.|1.9.8 (2026-12-28)|Eight.|");
    CHECK(texts("1.9.5") == "1.9.9 (2026-12-29)|Nine.|1.9.8 (2026-12-28)|Eight.|1.9.7 (2026-12-27)|Seven.|");
    CHECK(texts("1.9.8") == "Nine.|");   // a single release: the panel's title says which
    CHECK(texts("") == "Nine.|");        // a fresh install, from the settings page
    CHECK(texts("2.0.0") == "Nine.|");   // after a downgrade
}

TEST_CASE(TheNotesTreeIsOneTheRendererAccepts) {
    std::vector<NoteBlock> blocks = ampify::ParseReleaseNotes("Summary.\n\n### Themes\n\n- Fluent 2.1.0: a setting.\n");

    ampify::Json tree = ampify::ReleaseNotesTree(blocks);
    std::string error;

    CHECK(ampify::ValidateTree(tree, &error));
    CHECK(tree.Dump().find("Fluent 2.1.0: a setting.") != std::string::npos);
}

TEST_CASE(TheTreeOfManySkippedReleasesIsStillAccepted) {
    std::string changelog = "## 1.9.9 (2026-12-29)\n";
    for (int i = 0; i < 400; i++) changelog += "- Change.\n";
    changelog += "\n## 1.9.8 (2026-12-28)\n\n- Last.\n";
    std::string error;

    CHECK(ampify::ValidateTree(ampify::ReleaseNotesTree(ampify::ParseReleaseNotes(changelog)), &error));
}

TEST_CASE(ThePanelOpensAsAPopupTitledWithTheRelease) {
    ampify::UiModel model;

    CHECK(!ampify::OpenReleaseNotes(model, "1.7.0", "\n\n"));
    CHECK(ampify::OpenReleaseNotes(model, "1.7.0", "- One change.\n"));

    REQUIRE(model.Popups().size() == 1);
    CHECK(model.Popups()[0].elementId == ampify::kReleaseNotesOwner);
    CHECK(model.Title(ampify::kReleaseNotesOwner).value_or("").find("1.7.0") != std::string::npos);
}

TEST_CASE(ThePanelOpenedAgainReplacesItselfAndLeavesWhenClosed) {
    ampify::UiModel model;
    CHECK(ampify::OpenReleaseNotes(model, "1.7.0", "- One change.\n"));
    CHECK(ampify::OpenReleaseNotes(model, "1.7.0", "- One change.\n"));
    REQUIRE(model.Popups().size() == 1);

    CHECK(!ampify::TakeOwnPanelEvent(model, "sing", "popupClose"));
    CHECK(ampify::TakeOwnPanelEvent(model, ampify::kReleaseNotesOwner, "popupClose"));

    CHECK(model.Popups().empty());
}

TEST_CASE(TheBuildCarriesTheNewestReleasesFromThisOneDown) {
    // Empty while CHANGELOG.md has no section for this release yet; never the text of the next one.
    if (ampify::kReleaseNotes.empty()) return;
    CHECK(ampify::kReleaseNotes.starts_with("## " + std::string(ampify::kKitVersion) + " "));
    CHECK(ampify::kReleaseNotes.find("Unreleased") == std::string_view::npos);
    CHECK(ampify::NotesSince(ampify::kReleaseNotes, "1.9.5").size() > ampify::NotesSince(ampify::kReleaseNotes, "").size());
}

TEST_CASE(TheFirstCatalogReadingMarksNothingNew) {
    Settings state;
    std::vector<std::string> ids{"a", "b"};

    CHECK(ampify::NoteCatalogIds(state, ids).empty());
    CHECK(state.GetString(ampify::kMarketKnownKey, "") == "a,b");
}

TEST_CASE(AnElementThatCameSinceStaysNewUntilOpened) {
    Settings state = StateWith({{ampify::kMarketKnownKey, "a,b"}});
    std::vector<std::string> ids{"a", "c"};

    CHECK(ampify::NoteCatalogIds(state, ids) == std::vector<std::string>{"c"});
    CHECK(ampify::NoteCatalogIds(state, ids) == std::vector<std::string>{"c"});  // listed again, still new
    CHECK(ampify::MarkCatalogItemSeen(state, "c"));
    CHECK(!ampify::MarkCatalogItemSeen(state, "c"));
    CHECK(ampify::NoteCatalogIds(state, ids).empty());
}

TEST_CASE(ACatalogNotReadChangesNothing) {
    Settings state = StateWith({{ampify::kMarketKnownKey, "a"}, {ampify::kMarketNewKey, "a"}});

    CHECK(ampify::NoteCatalogIds(state, {}).empty());
    CHECK(state.GetString(ampify::kMarketNewKey, "") == "a");
}

TEST_CASE(Welcome_IsDueOnceAfterAFreshInstallOnly) {
    Settings fresh, updated, asked, none, chosen;
    ampify::NoteReleaseStart(fresh, "2.0.0");
    updated.Set(ampify::kRanVersionKey, "1.9.8");
    ampify::NoteReleaseStart(updated, "2.0.0");
    asked.Set(ampify::kWelcomeShownKey, "1");
    chosen.Set("theme.active", "glass");
    CHECK(ampify::WelcomeDue(fresh, none));
    CHECK(!ampify::WelcomeDue(updated, none));
    CHECK(!ampify::WelcomeDue(asked, none));
    CHECK(!ampify::WelcomeDue(fresh, chosen));
}

TEST_CASE(Welcome_LeavesTheModelOnceClosed) {
    ampify::UiModel model;
    ampify::OpenWelcome(model);
    CHECK(model.Popups().size() == 1);
    CHECK(ampify::TakeOwnPanelEvent(model, ampify::kWelcomeOwner, "popupClose"));
    CHECK(model.Popups().empty());
}
