#pragma once
// The noise that breaks the steps of a slow gradient (src/win/theme/gradient_brush.*).

#include <cstdint>
#include <vector>

namespace ampify::theme {

inline constexpr int kDitherSize = 256;

// Interleaved gradient noise (Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare", 2014): from
// 0 to 1, evenly spread, and even within each few pixels, where white noise clumps. `channel` moves the pattern, so that
// red, green and blue do not step together.
double DitherNoise(int x, int y, int channel);

// The noise as a bitmap file, kDitherSize square, 32 bits a pixel, opaque.
std::vector<std::uint8_t> DitherBitmap();

}  // namespace ampify::theme
