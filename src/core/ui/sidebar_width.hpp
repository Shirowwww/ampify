#pragma once

// apple.sidebarWidth: the width of Apple Music's open sidebar, as the user drags its right edge (win/sidebar/sidebar_width.cpp).
// 0 keeps Apple's own width (290 in Apple Music 1.1792). Pure arithmetic, for the kernel and its tests.

#include <algorithm>
#include <cmath>

namespace ampify {

inline constexpr int kSidebarWidthApple = 0;
// Narrower cuts the entries' names in the middle of a word; wider leaves the pages little room in a common window.
inline constexpr int kSidebarWidthMin = 180;
inline constexpr int kSidebarWidthMax = 480;

// The width a drag gives: where the pane started plus how far the pointer went, kept within the bounds and rounded.
// `outwards` is negative when the pane widens to the left (a sidebar mirrored by a theme's flow-direction: rtl).
inline int DraggedSidebarWidth(double startWidth, double moved, double outwards = 1) {
    if (outwards < 0) moved = -moved;
    const double width = std::isfinite(startWidth + moved) ? startWidth + moved : startWidth;
    return static_cast<int>(std::lround(std::clamp(width, double(kSidebarWidthMin), double(kSidebarWidthMax))));
}

// The width a stored value asks for: Apple's (0) for 0 or a value that is no width, else within the bounds.
inline int SidebarWidthOf(int stored) {
    if (stored <= kSidebarWidthApple) return kSidebarWidthApple;
    return std::clamp(stored, kSidebarWidthMin, kSidebarWidthMax);
}

}  // namespace ampify
