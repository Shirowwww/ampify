#include "../../src/core/ui/sidebar_width.hpp"
#include "../../src/core/ui/user_order.hpp"

#include <limits>
#include "../test.hpp"

using ampify::JoinOrder;
using ampify::ParseOrder;
using ampify::UserOrder;

using Keys = std::vector<std::string>;
using Order = std::vector<std::size_t>;

TEST_CASE(UserOrder_ASettingReadsAsItsKeysAndBack) {
    CHECK((ParseOrder("Radio|Home|Library") == Keys{"Radio", "Home", "Library"}));
    CHECK(ParseOrder("").empty());
    CHECK((ParseOrder("|Radio||Home|") == Keys{"Radio", "Home"}));
    CHECK(JoinOrder({"Radio", "Home"}) == "Radio|Home");
    CHECK(JoinOrder({"Radio", "", "A|B", "Home"}) == "Radio|Home");  // a key that would split is left out
}

TEST_CASE(UserOrder_NoChoiceKeepsApplesOrder) {
    CHECK((UserOrder({"Home", "New", "Radio"}, {}) == Order{0, 1, 2}));
}

TEST_CASE(UserOrder_TheNamedEntriesTakeTheWantedOrder) {
    CHECK((UserOrder({"Home", "New", "Radio"}, {"Radio", "Home", "New"}) == Order{2, 0, 1}));
}

// An app installed after the order was chosen stays where it shows; the named ones fill their own places.
TEST_CASE(UserOrder_AnEntryLeftOutKeepsItsPlace) {
    CHECK((UserOrder({"Home", "Stats", "Radio", "New"}, {"Radio", "New", "Home"}) == Order{2, 1, 3, 0}));
}

TEST_CASE(UserOrder_AnEntryThatWentIsSkipped) {
    CHECK((UserOrder({"Home", "Radio"}, {"Gone", "Radio", "Home"}) == Order{1, 0}));
}

TEST_CASE(UserOrder_TwoEntriesWithTheSameKeyKeepTheirOrder) {
    CHECK((UserOrder({"A", "B", "A"}, {"B", "A"}) == Order{1, 0, 2}));
}

// apple.sidebarWidth (core/ui/sidebar_width.hpp): the width a drag of the sidebar's edge gives, and the one a stored
// value asks for.
TEST_CASE(SidebarWidth_ADragMovesTheEdgeWithinTheBounds) {
    CHECK(ampify::DraggedSidebarWidth(290, -60) == 230);
    CHECK(ampify::DraggedSidebarWidth(290, 40.6) == 331);
    CHECK(ampify::DraggedSidebarWidth(290, -500) == ampify::kSidebarWidthMin);
    CHECK(ampify::DraggedSidebarWidth(290, 900) == ampify::kSidebarWidthMax);
    CHECK(ampify::DraggedSidebarWidth(290, std::numeric_limits<double>::quiet_NaN()) == 290);
}

TEST_CASE(SidebarWidth_AStoredValueAsksForApplesWidthOrOneWithinTheBounds) {
    CHECK(ampify::SidebarWidthOf(0) == ampify::kSidebarWidthApple);
    CHECK(ampify::SidebarWidthOf(-5) == ampify::kSidebarWidthApple);
    CHECK(ampify::SidebarWidthOf(20) == ampify::kSidebarWidthMin);
    CHECK(ampify::SidebarWidthOf(250) == 250);
    CHECK(ampify::SidebarWidthOf(5000) == ampify::kSidebarWidthMax);
}
