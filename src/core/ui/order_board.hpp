#pragma once

// The board of the settings page where the user puts Apple Music's entries and buttons in order (src/win/ui/
// order_board.cpp): a small Apple Music window. The sidebar's entries stand in a column at the left, the ones Ampify
// adds under a line, the buttons in a row at the bottom, the ones the real bar keeps in its "More" menu above it, the
// playlists in the space left. Where each part and each tile stands for a width, and the place a dragged tile takes.
// Pure arithmetic, for the board and its tests.

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace ampify {

inline constexpr double kBoardRow = 36;       // a tile with its name: an entry, a playlist, a button in the menu
inline constexpr double kBoardGap = 2;        // between two tiles
inline constexpr double kBoardTile = 38;      // a button of the bar
inline constexpr double kBoardBar = 64;       // the bar's height
inline constexpr double kBoardPad = 10;       // inside each part
inline constexpr double kBoardHeading = 30;   // the line above the playlists and above the menu's buttons
inline constexpr double kBoardDivider = 17;   // the line between Apple's entries and the added ones, its room included
inline constexpr double kBoardMenu = 214;
inline constexpr double kBoardListRoom = 200;   // the playlists beside the menu; with less they stand above it
inline constexpr double kBoardListWidth = 280;  // at most: a name's end stays near its picture
inline constexpr std::size_t kBoardListRows = 3;  // at least that many playlists in sight
inline constexpr double kBoardSong = 52;        // the cover at the start of the bar, with the space after it
inline constexpr double kBoardTransport = 92;   // the playback buttons drawn between the song and the buttons
inline constexpr double kBoardSmallestTile = 24;

struct BoardBox {
    double x = 0, y = 0, width = 0, height = 0;
    bool operator==(const BoardBox&) const = default;
};

struct BoardButton {
    int icons = 1;       // Apple's lyrics and queue buttons are one tile
    bool folds = false;  // goes into the "More" menu when the bar lacks room: Ampify's buttons, never Apple's
};

struct OrderBoardAsk {
    double width = 0;
    std::size_t entries = 0;
    std::size_t added = 0;
    std::size_t playlists = 0;
    std::vector<BoardButton> buttons;  // in their order
    std::size_t folded = 0;            // how many the real bar has in its menu now
};

struct OrderBoardPlan {
    double height = 0;
    BoardBox side, bar;
    BoardBox menu;              // width 0: every button fits
    BoardBox more;              // the "..." that opens it, at the end of the bar
    BoardBox list;              // the playlists' part under its heading, which scrolls; width 0: none
    double divider = 0;         // the middle of the line in the sidebar; 0: none
    double songLines = 0;       // the width of the song's two lines after its cover; 0: no room
    double transport = 0;       // where the playback buttons start; 0: no room
    std::vector<BoardBox> entries, added, buttons;
    std::vector<BoardBox> playlists;  // from the top of `list`
    std::vector<bool> inMenu;         // each button's
};

inline std::vector<BoardBox> BoardColumn(double x, double y, double width, std::size_t count) {
    std::vector<BoardBox> boxes;
    for (std::size_t row = 0; row < count; row++) {
        boxes.push_back({x, y + static_cast<double>(row) * (kBoardRow + kBoardGap), width, kBoardRow});
    }
    return boxes;
}

inline double BoardColumnHeight(std::size_t count) {
    return count == 0 ? 0 : static_cast<double>(count) * (kBoardRow + kBoardGap) - kBoardGap;
}

// The buttons in the menu, the last ones that fold: as many as in the real bar, more when the drawn one is too narrow
// for the others. Never one alone, whose place the "..." would take (as FoldPlaybarButtons).
inline std::vector<bool> BoardMenu(const std::vector<BoardButton>& buttons, std::size_t folded, double room) {
    const auto widthOf = [](const BoardButton& button) { return kBoardTile * button.icons + kBoardGap; };
    std::vector<bool> inMenu(buttons.size());
    double used = 0;
    std::size_t able = 0;
    for (const BoardButton& button : buttons) {
        used += widthOf(button);
        able += button.folds ? 1 : 0;
    }
    std::size_t count = 0;
    for (std::size_t index = buttons.size(); index-- > 0;) {
        if (!buttons[index].folds) continue;
        const double taken = count > 0 ? kBoardTile : 0;
        if (count >= std::min(folded, able) && used + taken <= room && count != 1) break;
        inMenu[index] = true;
        used -= widthOf(buttons[index]);
        count++;
    }
    if (count == 1) inMenu.assign(buttons.size(), false);
    return inMenu;
}

inline OrderBoardPlan PlanOrderBoard(const OrderBoardAsk& ask) {
    OrderBoardPlan plan;
    const double width = std::max(ask.width, 240.0);
    const double sideWidth = std::clamp(width * 0.37, 140.0, 214.0);

    // The sidebar.
    double y = kBoardPad;
    const double rowWidth = sideWidth - 2 * kBoardPad + 4;
    plan.entries = BoardColumn(kBoardPad - 2, y, rowWidth, ask.entries);
    y += BoardColumnHeight(ask.entries);
    if (ask.added > 0) {
        if (ask.entries > 0) {
            plan.divider = y + kBoardDivider / 2;
            y += kBoardDivider;
        }
        plan.added = BoardColumn(kBoardPad - 2, y, rowWidth, ask.added);
        y += BoardColumnHeight(ask.added);
    }
    double content = y + kBoardPad;

    // What is in the menu, and the height the playlists and the menu need.
    const double barRoom = width - 2 * kBoardPad - kBoardSong;
    plan.inMenu = BoardMenu(ask.buttons, ask.folded, barRoom);
    const auto inMenu = static_cast<std::size_t>(std::count(plan.inMenu.begin(), plan.inMenu.end(), true));
    const double middle = sideWidth + kBoardPad;
    const double middleWidth = width - middle - kBoardPad;
    const double menuWidth = inMenu ? std::min(kBoardMenu, middleWidth) : 0;
    const double menuHeight = inMenu ? kBoardHeading + BoardColumnHeight(inMenu) + 8 : 0;
    const bool beside = inMenu && middleWidth - menuWidth - kBoardPad >= kBoardListRoom;
    const double under = inMenu && !beside ? menuHeight + kBoardPad : 0;  // the menu under the playlists
    const double least = BoardColumnHeight(std::min(ask.playlists, kBoardListRows));
    content = std::max(content, (ask.playlists ? kBoardPad + kBoardHeading + least : 0) + under + kBoardPad);
    content = std::max(content, menuHeight + 2 * kBoardPad);

    plan.side = {0, 0, sideWidth, content};
    plan.bar = {0, content, width, kBoardBar};
    plan.height = content + kBoardBar;
    if (inMenu) plan.menu = {width - kBoardPad - menuWidth, content - kBoardPad - menuHeight, menuWidth, menuHeight};
    if (ask.playlists > 0) {
        const double top = kBoardPad + kBoardHeading;
        const double room = beside ? middleWidth - menuWidth - kBoardPad : middleWidth;
        plan.list = {middle, top, std::min(kBoardListWidth, room), content - top - under - kBoardPad / 2};
        plan.playlists = BoardColumn(0, 0, plan.list.width, ask.playlists);
    }

    // The bar, from its end: "...", then the buttons that stand in it.
    double used = inMenu ? kBoardTile : 0;
    for (std::size_t index = 0; index < ask.buttons.size(); index++) {
        if (!plan.inMenu[index]) used += kBoardTile * ask.buttons[index].icons + kBoardGap;
    }
    const double scale = used > barRoom ? std::max(barRoom / used, kBoardSmallestTile / kBoardTile) : 1;
    double x = width - kBoardPad - used * scale;
    const double tileTop = content + (kBoardBar - kBoardTile) / 2;
    const double free = x - kBoardPad - kBoardSong;
    if (free >= kBoardTransport + 16) plan.transport = kBoardPad + kBoardSong + (free - kBoardTransport) / 2;
    if (free >= kBoardTransport + 80) {
        plan.songLines = 54;
        plan.transport += plan.songLines / 2;
    }
    double row = plan.menu.y + kBoardHeading;
    for (std::size_t index = 0; index < ask.buttons.size(); index++) {
        if (plan.inMenu[index]) {
            plan.buttons.push_back({plan.menu.x + 6, row, plan.menu.width - 12, kBoardRow});
            row += kBoardRow + kBoardGap;
        } else {
            const double tile = kBoardTile * ask.buttons[index].icons * scale;
            plan.buttons.push_back({x, tileTop, tile, kBoardTile});
            x += tile + kBoardGap * scale;
        }
    }
    if (inMenu) plan.more = {x, tileTop, kBoardTile * scale, kBoardTile};
    return plan;
}

// `items` with the one at `from` moved to `to`.
template <typename T>
std::vector<T> BoardMoved(std::vector<T> items, std::size_t from, std::size_t to) {
    if (from >= items.size() || to >= items.size()) return items;
    T item = std::move(items[from]);
    items.erase(items.begin() + static_cast<std::ptrdiff_t>(from));
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(to), std::move(item));
    return items;
}

// The row of a column the pointer is over, or the nearest one.
inline std::size_t BoardRowAt(const std::vector<BoardBox>& rows, double y) {
    std::size_t row = 0;
    while (row + 1 < rows.size() && y >= rows[row + 1].y - kBoardGap / 2) row++;
    return row;
}

// The place a dragged button takes: the one that brings it nearest to the pointer. It is measured where the button
// would then stand, not where the one it replaces is now: with buttons of two widths, that one would trade places with
// it again at the next move.
inline std::size_t BoardButtonPlace(const OrderBoardAsk& ask, std::size_t from, double x, double y) {
    const auto away = [&](std::size_t to) {
        OrderBoardAsk moved = ask;
        moved.buttons = BoardMoved(ask.buttons, from, to);
        const BoardBox box = PlanOrderBoard(moved).buttons[to];
        const double dx = x - (box.x + box.width / 2);
        const double dy = y - (box.y + box.height / 2);
        return dx * dx + dy * dy;
    };
    std::size_t best = from;
    if (from >= ask.buttons.size()) return best;
    double nearest = away(from);
    for (std::size_t to = 0; to < ask.buttons.size(); to++) {
        if (const double distance = to == from ? nearest : away(to); distance < nearest) {
            nearest = distance;
            best = to;
        }
    }
    return best;
}

}  // namespace ampify
