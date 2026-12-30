#include "../../src/core/base/settings.hpp"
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
    CHECK(JoinOrder({"Radio", "", "Home"}) == "Radio|Home");
}

// A playlist's key is its name, which holds whatever its owner typed.
TEST_CASE(UserOrder_AnyPlaylistNameComesBackAsItWas) {
    for (const Keys& names : {Keys{"Rock | Metal", "Chill"}, Keys{"|", "||", "a|"}, Keys{"AC\\DC", "end\\", "\\|"},
                              Keys{"Soir\xC3\xA9" "e \xF0\x9F\x8E\xB5", "50 % = half"}}) {
        CHECK(ParseOrder(JoinOrder(names)) == names);
    }
}

TEST_CASE(UserOrder_ASettingWrittenBeforeReadsABackslashAsItIs) {
    CHECK((ParseOrder("AC\\DC|Home") == Keys{"AC\\DC", "Home"}));
}

// settings.txt trims a value: a name starting with a space, first of the order, came back without it.
TEST_CASE(UserOrder_ASpaceAtTheEdgeOfTheOrderIsKept) {
    for (const Keys& names : {Keys{" Top", "Chill"}, Keys{"Chill", "Late "}, Keys{" "}}) {
        const std::string text = JoinOrder(names);
        CHECK(ampify::KeepsItsValue(text));
        CHECK(ParseOrder(text) == names);
    }
}

// settings.txt refuses a value on two lines: one such name would lose the whole order.
TEST_CASE(UserOrder_ANameOnTwoLinesIsLeftOut) {
    CHECK((ParseOrder(JoinOrder({"Radio", "two\nlines", "Home"})) == Keys{"Radio", "Home"}));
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

// Two playlists may share a name: each one keeps the place it was given, not the first one's.
TEST_CASE(UserOrder_AnOrderThatNamesAKeyTwiceGivesEachItsPlace) {
    const Keys names{"Mix", "Rock", "Jazz", "Mix"};
    CHECK((UserOrder(names, names) == Order{0, 1, 2, 3}));
    CHECK((UserOrder({"A", "B", "A"}, {"A", "A", "B"}) == Order{0, 2, 1}));
    CHECK((UserOrder({"A", "B", "A", "A"}, {"A", "B", "A"}) == Order{0, 1, 2, 3}));  // one more since: after its last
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

// Mirrored by a theme (flow-direction: rtl), the pane stands on the right and its free edge is the left one.
TEST_CASE(SidebarWidth_AMirroredSidebarWidensToTheLeft) {
    CHECK(ampify::DraggedSidebarWidth(290, -60, -1) == 350);
    CHECK(ampify::DraggedSidebarWidth(290, 60, -1) == 230);
}

TEST_CASE(SidebarWidth_AStoredValueAsksForApplesWidthOrOneWithinTheBounds) {
    CHECK(ampify::SidebarWidthOf(0) == ampify::kSidebarWidthApple);
    CHECK(ampify::SidebarWidthOf(-5) == ampify::kSidebarWidthApple);
    CHECK(ampify::SidebarWidthOf(20) == ampify::kSidebarWidthMin);
    CHECK(ampify::SidebarWidthOf(250) == 250);
    CHECK(ampify::SidebarWidthOf(5000) == ampify::kSidebarWidthMax);
}
