#pragma once

// The vocabulary of Ampify.ui in one place: the primitives and what each one takes, the placements with their
// permission, and the limits of a tree. src/core/ui/ui_model.cpp validates from it, the natives clip their texts with it,
// and the JavaScript prelude reads it back (VocabularyJson) instead of keeping copies. Portable, no renderer.

#include <array>
#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

namespace ampify::uivocab {

// Limits of a tree sent by an element. The validation messages are written from these.
inline constexpr int kMaxTreeDepth = 8;
inline constexpr int kMaxTreeNodes = 400;  // 300 before 2.0
inline constexpr std::size_t kMaxText = 500;  // characters of one text attribute
inline constexpr double kMaxTooltipDelayMs = 10000;
inline constexpr double kMaxLength = 10000;  // width, height, minWidth, maxWidth, in pixels
inline constexpr double kMaxCorner = 1000;
inline constexpr double kMinRatio = 0.1;  // width over height
inline constexpr double kMaxRatio = 10;
inline constexpr double kMaxScale = 10;
inline constexpr double kMinTextSize = 8;
inline constexpr double kMaxTextSize = 120;
inline constexpr double kMaxLines = 100;
inline constexpr double kMaxPadding = 1000;  // each side
inline constexpr double kMaxTransitionMs = 10000;
inline constexpr int kMaxGridColumns = 12;
inline constexpr double kMaxGridGap = 1000;  // the space between the cells of a grid, in pixels
inline constexpr double kMinGridCell = 20;   // the least `minColumn` of a grid, in pixels
inline constexpr int kMaxSubmenuEntries = 20;

// Limits of the texts the natives take, in bytes: each is clipped at a character boundary (ClipUtf8).
inline constexpr std::size_t kMaxControlLabel = 60;
inline constexpr std::size_t kMaxControlIcon = 8000;
inline constexpr std::size_t kMaxTitle = 120;
inline constexpr std::size_t kMaxToastTitle = 120;
inline constexpr std::size_t kMaxToastText = 500;

// The style attributes of any node, and those of a box (stack, row, layer, card).
inline constexpr std::array<std::string_view, 9> kCommonStyle = {"opacity", "scale",  "transition", "enter", "align",
                                                                 "valign",  "grow",   "inert",      "span"};
inline constexpr std::array<std::string_view, 8> kBoxStyle = {"background", "padding",  "cornerRadius", "width",
                                                              "height",     "minWidth", "maxWidth",     "ratio"};

// Which style attributes beyond the common ones a primitive reads.
enum class StyleKind {
    Plain,  // none
    Box,    // background, padding, cornerRadius, sizes, ratio
    Image,  // fit, cornerRadius, width, height, ratio
    Text,   // size, weight, color, wrap, maxLines
    Grid,   // gap, columns, minColumn, maxRows
    Icon,   // color
};

struct Primitive {
    std::string_view name;
    bool children = false;  // may hold child nodes
    bool click = false;     // takes onClick
    bool change = false;    // takes onChange
    StyleKind style = StyleKind::Plain;
    bool textAlign = false;                // align means left, center or right instead of start, center, end, stretch
    std::string_view onlyChild;            // the one type of node it holds, if it holds one type only
    std::string_view container;            // the one parent it can sit in, if it has one
    std::string_view textAttribute;        // where the text children of a primitive without children go (React)
    double gap = -1;                       // spacing between children when the tree gives no `gap`; -1: none
};

inline constexpr Primitive kPrimitives[] = {
    {.name = "stack", .children = true, .style = StyleKind::Box, .gap = 8},
    {.name = "row", .children = true, .style = StyleKind::Box, .gap = 12},
    {.name = "text", .click = true, .style = StyleKind::Text, .textAlign = true, .textAttribute = "text"},
    {.name = "button", .click = true, .textAttribute = "label"},
    {.name = "toggle", .change = true, .textAttribute = "label"},
    {.name = "slider", .change = true},
    {.name = "list", .children = true, .gap = 4},
    {.name = "image", .click = true, .style = StyleKind::Image},
    {.name = "icon", .click = true, .style = StyleKind::Icon},
    {.name = "card", .children = true, .click = true, .style = StyleKind::Box},
    {.name = "textfield", .change = true},
    {.name = "dropdown", .children = true, .change = true, .onlyChild = "option"},
    {.name = "option", .container = "dropdown", .textAttribute = "label"},
    {.name = "layer", .children = true, .style = StyleKind::Box},
    // A lyrics node reports the start of the line the user picked, in ms.
    {.name = "lyrics", .change = true, .style = StyleKind::Text},
    {.name = "grid", .children = true, .style = StyleKind::Grid},
    {.name = "tabs", .children = true, .onlyChild = "tab", .gap = 4},
    {.name = "tab", .click = true, .container = "tabs"},
    {.name = "menu", .children = true, .onlyChild = "item"},
    {.name = "item", .click = true, .container = "menu"},
    // A bar filled to `value` out of `max`; without a value it moves on its own, for a wait of unknown length.
    {.name = "progress"},
    {.name = "checkbox", .change = true, .textAttribute = "label"},
    {.name = "divider"},
    // Apple's spinning ring, for a wait of unknown length.
    {.name = "spinner"},
};

constexpr std::span<const Primitive> Primitives() { return kPrimitives; }

// Whether a renderer's table, one row per node type, names every primitive once and nothing else: checked while
// compiling, so a primitive added above does not build until each table says what it does with it.
template <typename Row, std::size_t Count>
consteval bool CoversPrimitives(const Row (&rows)[Count]) {
    for (const Primitive& primitive : kPrimitives) {
        int found = 0;
        for (const Row& row : rows) found += row.type == primitive.name;
        if (found != 1) return false;
    }
    return Count == std::size(kPrimitives);
}

const Primitive* FindPrimitive(std::string_view name);

// Whether a node of some type reads the attribute `name` (docs/extensions/api-interface.md, "Nodes").
bool IsAttribute(std::string_view name);

// Where a placement shows: the top bar or the play bar, the sidebar, or a menu.
enum class Slot { Bar, Sidebar, Menu };

struct Placement {
    std::string_view name;
    std::string_view permission;
    Slot slot;
};

std::span<const Placement> Placements();
const Placement* FindPlacement(std::string_view name);

// The default spacing of a primitive's children, or `fallback` when it has none.
double DefaultGap(std::string_view primitive, double fallback);

// The lists the JavaScript prelude needs, as one JSON object: containers, place, box, textAttribute and
// maxSubmenuEntries.
std::string VocabularyJson();

}  // namespace ampify::uivocab
