#include "glass_edge.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::theme {

namespace {

constexpr double kEdgeWidth = 14;     // how far in the glass bends the light
constexpr double kThinnest = 0.35;    // the share of the tint on the outline itself
constexpr double kLineWidth = 1.1;    // the bright line
constexpr double kLineSoftness = 0.9; // over which it fades into the glass
constexpr double kLightX = -0.5;      // where the light comes from, a unit vector
constexpr double kLightY = -0.866;

double Smooth(double from, double to, double value) {
    const double t = std::clamp((value - from) / (to - from), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

}  // namespace

int GlassEdgeInset(double radius) {
    return static_cast<int>(std::ceil(std::max(std::clamp(radius, 0.0, kMaxGlassRadius), kEdgeWidth)));
}

GlassEdge GlassEdgeAt(double x, double y, double size, double radius) {
    const double half = size / 2;
    const double px = x - half;
    const double py = y - half;
    const double r = std::min(radius, half);
    const double qx = std::abs(px) - half + r;
    const double qy = std::abs(py) - half + r;
    // The distance to the outline, and which way the outline faces at the nearest point.
    double depth = 0;
    double nx = 0;
    double ny = 0;
    if (qx > 0 && qy > 0) {
        const double length = std::hypot(qx, qy);
        depth = r - length;
        nx = qx / length;
        ny = qy / length;
    } else if (qx > qy) {
        depth = r - qx;
        nx = 1;
    } else {
        depth = r - qy;
        ny = 1;
    }
    const double facing = std::copysign(nx, px) * kLightX + std::copysign(ny, py) * kLightY;
    const double strength = 0.16 + 0.62 * std::pow(std::max(facing, 0.0), 1.5) + 0.34 * std::pow(std::max(-facing, 0.0), 2);
    const double line = 1 - Smooth(kLineWidth, kLineWidth + kLineSoftness, depth);
    const double edge = 1 - Smooth(0, kEdgeWidth, depth);
    return {std::clamp(strength * line + 0.10 * edge * edge * (0.4 + strength), 0.0, 1.0),
            1 - (1 - kThinnest) * edge * edge};
}

std::vector<std::uint8_t> GlassEdgeBitmap(double radius, GlassEdgePart part) {
    constexpr std::uint32_t kInfo = 124;  // BITMAPV5HEADER, the one that carries transparency
    constexpr std::uint32_t kHeader = 14 + kInfo;
    constexpr std::uint32_t kBitFields = 3;
    constexpr std::uint32_t kSrgb = 0x73524742;
    const double side = 2.0 * GlassEdgeInset(radius) + 1;
    const int pixels = static_cast<int>(side) * kGlassEdgeScale;
    const std::uint32_t bytes = static_cast<std::uint32_t>(pixels) * pixels * 4;
    std::vector<std::uint8_t> file;
    file.reserve(kHeader + bytes);
    auto put = [&](std::uint32_t value, int count) {
        for (int i = 0; i < count; i++) file.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    put('B' | 'M' << 8, 2);
    put(kHeader + bytes, 4);
    put(0, 4);
    put(kHeader, 4);
    put(kInfo, 4);
    put(static_cast<std::uint32_t>(pixels), 4);
    put(static_cast<std::uint32_t>(-pixels), 4);  // the first line is the top one
    put(1, 2);
    put(32, 2);
    put(kBitFields, 4);
    put(bytes, 4);
    for (int i = 0; i < 4; i++) put(0, 4);
    for (std::uint32_t mask : {0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u}) put(mask, 4);
    put(kSrgb, 4);
    while (file.size() < kHeader) file.push_back(0);
    for (int y = 0; y < pixels; y++) {
        for (int x = 0; x < pixels; x++) {
            const GlassEdge edge =
                GlassEdgeAt((x + 0.5) / kGlassEdgeScale, (y + 0.5) / kGlassEdgeScale, side, radius);
            put(0x00FFFFFF, 3);
            put(static_cast<std::uint32_t>(std::lround(255 * (part == GlassEdgePart::Light ? edge.light : edge.tint))), 1);
        }
    }
    return file;
}

}  // namespace ampify::theme
