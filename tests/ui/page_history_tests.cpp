#include "../../src/core/ui/page_history.hpp"
#include "../test.hpp"

using ampify::PageRoute;
using ampify::ReachableSteps;
using ampify::TrailSteps;

using Steps = std::vector<std::size_t>;

namespace {

const PageRoute kList{"marketplace", "/marketplace"};
const PageRoute kDetail{"marketplace", "/marketplace/item"};
const PageRoute kStats{"listening-stats", "/stats"};

bool AllThere(const PageRoute&) {
    return true;
}

bool StatsGone(const PageRoute& route) {
    return route != kStats;
}

}  // namespace

TEST_CASE(PageHistory_TheTrailNamesEachElementOnce) {
    CHECK((TrailSteps({kStats, kList}, kDetail, AllThere) == Steps{0}));
    CHECK((TrailSteps({kList, kDetail}, kStats, AllThere) == Steps{1}));
    CHECK((ReachableSteps({kStats, kList}, AllThere) == Steps{0, 1}));
}

// An extension's page, then the Marketplace, where the extension is uninstalled.
TEST_CASE(PageHistory_AnUninstalledPageIsPassedOver) {
    CHECK(ReachableSteps({kStats}, StatsGone).empty());
    CHECK(TrailSteps({kStats}, kList, StatsGone).empty());
    CHECK((ReachableSteps({kStats, kList}, StatsGone) == Steps{1}));
}

TEST_CASE(PageHistory_TheTrailClosesUpAroundAPageThatWent) {
    CHECK(TrailSteps({kList, kStats}, kDetail, StatsGone).empty());  // the arrow leads back to the list
    CHECK((ReachableSteps({kList, kStats}, StatsGone) == Steps{0}));
}
