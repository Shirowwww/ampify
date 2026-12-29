#include "../../src/core/ui/order_board.hpp"

#include "../test.hpp"

using namespace ampify;

namespace {

// Volume, AirPlay, lyrics and queue, then `added` buttons of Ampify's.
OrderBoardAsk Ask(double width, std::size_t added, std::size_t folded) {
    OrderBoardAsk ask{width, 5, 5, 11, {{1, false}, {1, false}, {2, false}}, folded};
    ask.buttons.resize(3 + added, BoardButton{1, true});
    return ask;
}

bool Inside(const BoardBox& box, const BoardBox& around) {
    return box.x >= around.x && box.y >= around.y && box.x + box.width <= around.x + around.width + 0.01 &&
           box.y + box.height <= around.y + around.height + 0.01;
}

bool Apart(const BoardBox& a, const BoardBox& b) {
    return a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y || b.y + b.height <= a.y;
}

std::size_t InMenu(const OrderBoardPlan& plan) {
    return static_cast<std::size_t>(std::count(plan.inMenu.begin(), plan.inMenu.end(), true));
}

}  // namespace

TEST_CASE(OrderBoard_EveryPartHoldsItsTilesAtEveryWidth) {
    for (double width = 300; width <= 700; width += 20) {
        for (std::size_t added = 0; added <= 9; added++) {
            for (std::size_t folded = 0; folded <= added; folded++) {
                const OrderBoardPlan plan = PlanOrderBoard(Ask(width, added, folded));
                for (const BoardBox& box : plan.entries) CHECK(Inside(box, plan.side));
                for (const BoardBox& box : plan.added) CHECK(Inside(box, plan.side));
                for (std::size_t i = 0; i < plan.buttons.size(); i++) {
                    CHECK(Inside(plan.buttons[i], plan.inMenu[i] ? plan.menu : plan.bar));
                    for (std::size_t j = 0; j < i; j++) CHECK(Apart(plan.buttons[i], plan.buttons[j]));
                }
                CHECK(Apart(plan.list, plan.side));
                CHECK(Apart(plan.list, plan.bar));
                if (InMenu(plan)) {
                    CHECK(Apart(plan.list, plan.menu));
                    CHECK(Apart(plan.menu, plan.side));
                    CHECK(Inside(plan.more, plan.bar));
                }
                CHECK(plan.list.height >= BoardColumnHeight(kBoardListRows));
            }
        }
    }
}

TEST_CASE(OrderBoard_TheMenuHoldsTheLastButtonsOfAmpify) {
    const OrderBoardPlan plan = PlanOrderBoard(Ask(608, 6, 3));
    CHECK(plan.inMenu == std::vector<bool>({false, false, false, false, false, false, true, true, true}));
    CHECK(InMenu(PlanOrderBoard(Ask(608, 6, 0))) == 0);
    CHECK(PlanOrderBoard(Ask(608, 6, 0)).menu.width == 0);
    CHECK(InMenu(PlanOrderBoard(Ask(340, 6, 0))) >= 2);  // the drawn bar is too narrow for them
}

TEST_CASE(OrderBoard_AppleButtonsNeverGoIntoTheMenu) {
    OrderBoardAsk ask = Ask(608, 6, 3);
    ask.buttons = BoardMoved(ask.buttons, 0, 8);  // the volume last
    const OrderBoardPlan plan = PlanOrderBoard(ask);
    CHECK(!plan.inMenu[8]);
    CHECK(InMenu(plan) == 3);
}

TEST_CASE(OrderBoard_WithoutPlaylistsOrAddedEntriesTheirPartsAreNotDrawn) {
    const OrderBoardPlan plan = PlanOrderBoard({608, 5, 0, 0, {{1, false}}, 0});
    CHECK(plan.divider == 0);
    CHECK(plan.list.width == 0);
    CHECK(plan.menu.width == 0);
}

TEST_CASE(OrderBoard_ADraggedEntryTakesTheRowUnderThePointer) {
    const std::vector<BoardBox> rows = BoardColumn(0, 10, 200, 4);
    CHECK(BoardRowAt(rows, -50) == 0);
    CHECK(BoardRowAt(rows, 30) == 0);
    CHECK(BoardRowAt(rows, rows[2].y + 5) == 2);
    CHECK(BoardRowAt(rows, 900) == 3);
    CHECK(BoardMoved(std::vector<int>{1, 2, 3, 4}, 3, 1) == std::vector<int>({1, 4, 2, 3}));
    CHECK(BoardMoved(std::vector<int>{1, 2}, 0, 5) == std::vector<int>({1, 2}));
}

// Over a button twice as wide, taking the nearest place traded the two again at every move of the pointer.
TEST_CASE(OrderBoard_ADraggedButtonSettlesWhereverThePointerStops) {
    for (std::size_t from = 0; from < 9; from++) {
        for (double x = 0; x <= 608; x += 7) {
            for (double y : {260.0, 330.0, 420.0}) {
                OrderBoardAsk ask = Ask(608, 6, 3);
                const std::size_t to = BoardButtonPlace(ask, from, x, y);
                ask.buttons = BoardMoved(ask.buttons, from, to);
                CHECK(BoardButtonPlace(ask, to, x, y) == to);
            }
        }
    }
}

TEST_CASE(OrderBoard_AButtonDraggedFromTheMenuEntersTheBar) {
    OrderBoardAsk ask = Ask(608, 6, 3);
    const OrderBoardPlan before = PlanOrderBoard(ask);
    const BoardBox airplay = before.buttons[1];
    const std::size_t to = BoardButtonPlace(ask, 7, airplay.x + airplay.width / 2, airplay.y + 10);
    CHECK(to == 1);
    ask.buttons = BoardMoved(ask.buttons, 7, to);
    const OrderBoardPlan after = PlanOrderBoard(ask);
    CHECK(!after.inMenu[1]);
    CHECK(InMenu(after) == 3);
}
