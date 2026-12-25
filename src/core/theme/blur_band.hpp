#pragma once

// Where a filter with edges (`blur(6px) edges(12% 34%)`) leaves the element itself on screen. The element is cut to
// that band and copies of it show above and below: both must meet between the same two rows of the screen, or one row
// shows twice, a bright line through the text, or not at all. For src/win/theme/element_blur.cpp and its tests.

#include <algorithm>
#include <cmath>

namespace ampify::theme {

struct SharpBand {
    float top = 0;     // in the element's own units, on a whole pixel of the screen
    float bottom = 0;  // never above `top`
};

// `top` and `bottom` are the blurred shares of `height`; `scale` the pixels in one unit (1.25 at 125 %).
inline SharpBand SharpBandOf(float height, float top, float bottom, float scale) {
    if (!(height > 0)) return {};
    const float pixels = scale > 0 ? scale : 1.0f;
    auto onPixel = [&](float at) { return std::round(at * pixels) / pixels; };
    const float from = top > 0 ? onPixel(height * top) : 0.0f;
    const float to = bottom > 0 ? onPixel(height * (1.0f - bottom)) : height;
    return {from, std::max(from, to)};
}

}  // namespace ampify::theme
