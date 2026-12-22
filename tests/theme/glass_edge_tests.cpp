#include "../../src/core/theme/glass_edge.hpp"

#include "../test.hpp"

namespace th = ampify::theme;

TEST_CASE(GlassEdge_LightIsStrongestAtTheTopLeftAndGoneInside) {
    constexpr double kSize = 200;
    constexpr double kRadius = 20;
    const double topLeft = th::GlassEdgeAt(6.2, 6.2, kSize, kRadius).light;
    const double topRight = th::GlassEdgeAt(kSize - 6.2, 6.2, kSize, kRadius).light;
    const double bottomRight = th::GlassEdgeAt(kSize - 6.2, kSize - 6.2, kSize, kRadius).light;

    CHECK(topLeft > bottomRight);
    CHECK(bottomRight > topRight);
    CHECK(th::GlassEdgeAt(100, 100, kSize, kRadius).light == 0);
    CHECK(th::GlassEdgeAt(100, 100, kSize, kRadius).tint == 1);
    CHECK(th::GlassEdgeAt(100, 0.5, kSize, kRadius).tint < 0.5);
}

TEST_CASE(GlassEdge_TheOutlineIsEvenAlongASideSoItStretches) {
    CHECK(th::GlassEdgeAt(60, 0.5, 200, 20).light == th::GlassEdgeAt(100, 0.5, 200, 20).light);
    CHECK(th::GlassEdgeInset(42) == 42);
    CHECK(th::GlassEdgeInset(4) == 14);  // the edge is wider than a small corner
}

TEST_CASE(GlassEdge_BitmapHoldsTwoCornersWithTransparency) {
    const std::vector<std::uint8_t> file = th::GlassEdgeBitmap(20, th::GlassEdgePart::Tint);
    constexpr size_t kPixels = (2 * 20 + 1) * th::kGlassEdgeScale;

    CHECK(file.size() == 138 + 4 * kPixels * kPixels);
    CHECK(file[0] == 'B' && file[1] == 'M' && file[14] == 124 && file[28] == 32);
    CHECK(file[138 + 4 * (kPixels * (kPixels / 2) + kPixels / 2) + 3] == 255);
}
