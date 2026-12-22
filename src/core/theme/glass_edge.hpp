#pragma once
// The edge of a pane of liquid glass (src/win/theme/glass_brush.*): the light that runs along its outline, and how much
// thinner its tint is there. Drawn once for a corner radius, then stretched to the pane as a nine-grid.

#include <cstdint>
#include <vector>

namespace ampify::theme {

inline constexpr int kGlassEdgeScale = 2;  // picture pixels in one pixel of the page
inline constexpr double kMaxGlassRadius = 100;

// The side of a corner of the picture, in pixels of the page: the radius, and at least the width of the edge.
int GlassEdgeInset(double radius);

// At `x`, `y` in the page's pixels from the pane's top left corner, for a pane of `size` pixels. `light` is the white laid
// over the glass, from 0 to 1: strongest at the top left, where the light comes from, then at the bottom right.
// `tint` is the share of the tint that stays, which grows to 1 away from the outline.
struct GlassEdge {
    double light = 0;
    double tint = 1;
};
GlassEdge GlassEdgeAt(double x, double y, double size, double radius);

enum class GlassEdgePart { Light, Tint };

// One part as a bitmap file with transparency, two corners and one stretched pixel wide.
std::vector<std::uint8_t> GlassEdgeBitmap(double radius, GlassEdgePart part);

}  // namespace ampify::theme
