// The sharp middle of a filter with edges, on whole pixels (src/core/theme/blur_band.hpp).

#include <cmath>

#include "../../src/core/theme/blur_band.hpp"
#include "../test.hpp"

namespace {

bool OnPixel(float at, float scale) { return std::fabs(at * scale - std::round(at * scale)) < 1e-3f; }

}  // namespace

TEST_CASE(BlurBand_MeetsTheCopiesOnAWholePixelAtEverySize) {
    for (float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f}) {
        for (int height = 300; height < 1500; height += 7) {
            const auto band = ampify::theme::SharpBandOf(static_cast<float>(height), 0.12f, 0.34f, scale);
            CHECK(OnPixel(band.top, scale) && OnPixel(band.bottom, scale));
            CHECK(std::fabs(band.top - height * 0.12f) <= 0.5f / scale + 1e-3f);
            CHECK(std::fabs(band.bottom - height * 0.66f) <= 0.5f / scale + 1e-3f);
        }
    }
}

TEST_CASE(BlurBand_ASideWithoutBlurReachesTheEdge) {
    const auto band = ampify::theme::SharpBandOf(500.4f, 0, 0.5f, 1);
    CHECK(band.top == 0 && band.bottom == 250);
    CHECK(ampify::theme::SharpBandOf(500.4f, 0.1f, 0, 1).bottom == 500.4f);
    CHECK(ampify::theme::SharpBandOf(0, 0.1f, 0.1f, 1).bottom == 0);
    const auto nothing = ampify::theme::SharpBandOf(3, 0.5f, 0.5f, 1);
    CHECK(nothing.top == nothing.bottom);
}
