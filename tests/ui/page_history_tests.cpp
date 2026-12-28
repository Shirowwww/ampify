#include "../../src/core/ui/page_history.hpp"
#include "../test.hpp"

using ampify::PageRoute;
using ampify::ReachableSteps;
using ampify::TrailStart;
using ampify::TrailSteps;

using Steps = std::vector<std::size_t>;

namespace {

const PageRoute kList{"marketplace", "/marketplace"};
const PageRoute kDetail{"marketplace", "/marketplace/item"};
const PageRoute kStats{"listening-stats", "/stats"};
const PageRoute kHistory{"play-history", "/play-history"};
const PageRoute kSettings{"ampify", "/ampify/settings"};

bool AllThere(const PageRoute&) {
    return true;
}

bool StatsGone(const PageRoute& route) {
    return route != kStats;
}

// As the interface has it: only the settings page is opened from another element's page, and leads to the Marketplace.
bool SettingsLink(const PageRoute& from, const PageRoute& to) {
    return to == kSettings || (from == kSettings && to == kList);
}

}  // namespace

TEST_CASE(PageHistory_TheTrailNamesEachElementOnce) {
    CHECK((TrailSteps({kList, kDetail}, kSettings, AllThere, SettingsLink) == Steps{1}));
    CHECK((TrailSteps({kSettings, kList}, kDetail, AllThere, SettingsLink) == Steps{0}));
    CHECK((ReachableSteps({kStats, kList}, AllThere) == Steps{0, 1}));
}

// Stats, New releases, Play history, Marketplace, one after the other in the sidebar: each is a place of its own.
TEST_CASE(PageHistory_APageOpenedFromTheSidebarStartsTheTrailAgain) {
    CHECK(TrailSteps({kStats}, kHistory, AllThere, SettingsLink).empty());
    CHECK(TrailSteps({kStats, kHistory}, kList, AllThere, SettingsLink).empty());
    CHECK((TrailSteps({kStats, kList}, kSettings, AllThere, SettingsLink) == Steps{1}));
    CHECK(TrailSteps({kList, kSettings}, kStats, AllThere, SettingsLink).empty());
    CHECK((ReachableSteps({kStats, kHistory}, AllThere) == Steps{0, 1}));  // the arrow still goes back to them
}

TEST_CASE(PageHistory_TheTrailStartsAfterTheLastJump) {
    CHECK(TrailStart({}, kSettings, SettingsLink) == std::size_t{0});
    CHECK(TrailStart({kSettings}, kList, SettingsLink) == std::size_t{0});
    CHECK(TrailStart({kSettings}, kStats, SettingsLink) == std::size_t{1});
    CHECK(TrailStart({kStats, kList}, kDetail, SettingsLink) == std::size_t{1});
}

// An extension's page, then the Marketplace, where the extension is uninstalled.
TEST_CASE(PageHistory_AnUninstalledPageIsPassedOver) {
    CHECK(ReachableSteps({kStats}, StatsGone).empty());
    CHECK(TrailSteps({kStats}, kList, StatsGone, SettingsLink).empty());
    CHECK((ReachableSteps({kStats, kList}, StatsGone) == Steps{1}));
}

TEST_CASE(PageHistory_TheTrailClosesUpAroundAPageThatWent) {
    CHECK(TrailSteps({kList, kStats}, kDetail, StatsGone, SettingsLink).empty());  // the arrow leads back to the list
    CHECK((ReachableSteps({kList, kStats}, StatsGone) == Steps{0}));
}
