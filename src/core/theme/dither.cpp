#include "dither.hpp"

#include <cmath>
#include <cstddef>

namespace ampify::theme {

double DitherNoise(int x, int y, int channel) {
    constexpr double kChannelStep = 5.588238;  // Jimenez's own step between two frames
    const double u = x + kChannelStep * channel, v = y + kChannelStep * channel;
    const double inner = 0.06711056 * u + 0.00583715 * v;
    const double outer = 52.9829189 * (inner - std::floor(inner));
    return outer - std::floor(outer);
}

std::vector<std::uint8_t> DitherBitmap() {
    constexpr std::uint32_t kHeader = 54;
    constexpr std::uint32_t kBytes = kDitherSize * kDitherSize * 4;
    std::vector<std::uint8_t> file;
    file.reserve(kHeader + kBytes);
    auto put = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++) file.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    file.push_back('B');
    file.push_back('M');
    put(kHeader + kBytes, 4);
    put(0, 4);
    put(kHeader, 4);
    put(40, 4);  // BITMAPINFOHEADER
    put(kDitherSize, 4);
    put(kDitherSize, 4);
    put(1, 2);
    put(32, 2);
    put(0, 4);
    put(kBytes, 4);
    for (int i = 0; i < 4; i++) put(0, 4);
    for (int y = 0; y < kDitherSize; y++) {
        for (int x = 0; x < kDitherSize; x++) {
            for (int channel : {2, 1, 0}) file.push_back(static_cast<std::uint8_t>(DitherNoise(x, y, channel) * 256));
            file.push_back(255);
        }
    }
    return file;
}

}  // namespace ampify::theme
