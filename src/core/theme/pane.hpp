#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tree.hpp"

namespace ampify::theme {

// A SplitView's template lays out its pane, `Grid#PaneRoot` under the template's root grid: its width is bound to
// the open pane length, its column and alignment are set by the pane's visual states. A theme that takes those over
// lets the pane follow its content, and Apple's lyrics size their lines from the pane: WinUI's layout then never
// settles and ends the app (AG_E_LAYOUT_CYCLE). The engine keeps those to the template, for every theme.

// The index of the SplitView whose template places the element at `position` as its pane, or -1.
int PaneOwner(const std::vector<NodeInfo>& nodes, int position);

// The sidebar's pane (`Grid#PaneRoot` of `SplitView#RootSplitView`), the Border it holds and the column in that
// (`Grid#PaneContentGrid`): the layers an opacity makes see-through as a whole, the pages showing through them while the
// pane is open over them. Elements inside the column are drawn over its fill, and are not listed.
bool SidebarPaneLayer(const std::vector<NodeInfo>& nodes, int position);

// True for a property the pane's visual states set: a theme's value there is refused.
bool TemplatePlacesPane(std::string_view property);

// `width: auto` on a pane: the open pane length (a Length text) less the left and right of `margin` (a Thickness
// text, "left,top,right,bottom"), so the pane fits its column instead of being cut by its margin. Never below 0.
// Nothing when either cannot be read.
std::optional<double> FittedPaneWidth(std::string_view openPaneLength, std::string_view margin);

// A Thickness text ("left,top,right,bottom") as its four numbers; nothing when it is not four finite numbers.
std::optional<std::array<double, 4>> ThicknessSides(std::string_view text);

// window-inset-left and -right (tree.hpp): `margin` (a Thickness text) with the given sides measured from the window's
// edges instead of the parent's, the parent laid out at `parent` in a window `windowWidth` wide. A side is measured
// again only where `margin` reaches past the parent (negative). Nothing when the margin cannot be read.
std::optional<std::string> WindowInsetMargin(std::string_view margin, std::optional<double> left,
                                             std::optional<double> right, const NodeBox& parent, double windowWidth);

// WinUI rounds a panel's background and border, never what it holds: a child that paints into a rounded corner
// squares it again. A rounded pane clips its content to the corners inside its border (CSS's inner radius).
struct CornerEllipse {
    double x = 0;
    double y = 0;
};

// Top left, top right, bottom right, bottom left, from the corner radii in that order and the border's left, top,
// right and bottom: each corner less the side border it meets across and the top or bottom one down, never below 0.
std::array<CornerEllipse, 4> InnerCorners(const std::array<double, 4>& radius, const std::array<double, 4>& border);

// True when one of the corners is rounded at all.
bool Rounded(const std::array<CornerEllipse, 4>& corners);

}  // namespace ampify::theme
