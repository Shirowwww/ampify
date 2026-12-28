#pragma once

// WCAG 2 luminance and contrast, for the theme engine and the artwork colours.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ampify {

// Relative luminance of an sRGB colour, 0 (black) to 1 (white).
inline double LuminanceOf(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    auto linear = [](std::uint8_t channel) {
        double value = channel / 255.0;
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b);
}

// Contrast ratio of two relative luminances, from 1 (the same) to 21 (black on white).
inline double ContrastOfLuminances(double a, double b) {
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

// Relative luminance under which white text has a contrast of 7:1: (1 + 0.05) / (L + 0.05) >= 7.
inline constexpr double kDarkestForWhiteText = 0.1;

}  // namespace ampify
