#include "../../src/core/theme/dither.hpp"

#include <array>
#include <cmath>
#include <cstdlib>

#include "../test.hpp"

namespace th = ampify::theme;

// A gradient rounded with the noise keeps its colour on average: every value as often as another, in each channel, and
// within a few pixels too, or the noise would show as grain.
TEST_CASE(Dither_NoiseIsEvenEverywhere) {
    for (int channel = 0; channel < 3; channel++) {
        std::array<int, 16> count{};
        for (int y = 0; y < th::kDitherSize; y++) {
            for (int x = 0; x < th::kDitherSize; x++) {
                const double value = th::DitherNoise(x, y, channel);
                CHECK(value >= 0 && value < 1);
                count[static_cast<size_t>(value * 16)]++;
            }
        }
        const int even = th::kDitherSize * th::kDitherSize / 16;
        for (int found : count) CHECK(std::abs(found - even) < even / 20);
        for (int y = 0; y < th::kDitherSize; y += 8) {
            for (int x = 0; x < th::kDitherSize; x += 8) {
                double sum = 0;
                for (int i = 0; i < 64; i++) sum += th::DitherNoise(x + i % 8, y + i / 8, channel);
                CHECK(std::abs(sum / 64 - 0.5) < 0.08);
            }
        }
    }
}

TEST_CASE(Dither_BitmapHoldsTheNoise) {
    const std::vector<std::uint8_t> file = th::DitherBitmap();
    CHECK(file.size() == 54u + 4u * th::kDitherSize * th::kDitherSize);
    CHECK(file[0] == 'B' && file[1] == 'M' && file[10] == 54 && file[28] == 32);
    CHECK(file[54] == static_cast<std::uint8_t>(th::DitherNoise(0, 0, 2) * 256) && file[57] == 255);
}
