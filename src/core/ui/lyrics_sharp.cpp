#include "lyrics_sharp.hpp"

#include <algorithm>
#include <cmath>

namespace ampify {

namespace {

constexpr float kRounding = 0.75f;  // pixels: a rounded size is at most half a pixel off

bool Usable(float value, float scale) { return std::isfinite(value) && std::isfinite(scale) && scale > 0; }

}  // namespace

float OnPixel(float value, float scale) { return Usable(value, scale) ? std::round(value * scale) / scale : value; }

float RiseOnPixels(float height, float scale) {
    if (!Usable(height, scale) || height <= 0) return height;
    return std::max(1.0f, std::floor(height * scale)) / scale;
}

bool DrawnToSize(float pixels, float size, float scale) {
    return Usable(size, scale) && size > 0 && std::abs(pixels - std::max(1.0f, size) * scale) <= kRounding;
}

}  // namespace ampify
