#include "first_looks.hpp"

#include <array>
#include <cstdint>

namespace ampify::theme {

namespace {

constexpr Argb Colour(std::uint32_t rgb) {
    return {255, static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>(rgb >> 8),
            static_cast<std::uint8_t>(rgb)};
}

struct Sizes {
    double gap, corner, barCorner, barShare;
};

// `colours` in the order of Look's own: window, page, sidebar, bar, card, text, muted, accent.
constexpr Look Row(bool dark, const std::array<std::uint32_t, 8>& colours, Sizes sizes, BarPlace place) {
    return {dark, Colour(colours[0]), Colour(colours[1]), Colour(colours[2]), Colour(colours[3]), Colour(colours[4]),
            Colour(colours[5]), Colour(colours[6]), Colour(colours[7]), sizes.gap, sizes.corner, sizes.barCorner,
            sizes.barShare, place, false};
}

constexpr FirstLook kLooks[] = {
    {"glass", "Glass", true,
     Row(true, {0x0B0D12, 0x282147, 0x282147, 0x282147, 0x393255, 0xF2F6FF, 0xA8B6D6, 0x4FD1FF}, {12, 20, 42, 1}, BarPlace::Bottom),
     Row(false, {0xE9F0FB, 0xF2F7FE, 0xF2F7FE, 0xF2F7FE, 0xFFFFFF, 0x0E1424, 0x46536E, 0x0078C8}, {12, 20, 42, 1}, BarPlace::Bottom)},
    {"cupertino", "Cupertino", true,
     Row(true, {0x1E1E1E, 0x1E1E1E, 0x282829, 0x27272A, 0x2C2C2E, 0xF5F5F7, 0x98989D, 0xFA2D48}, {10, 16, 34, 0.694444}, BarPlace::Bottom),
     Row(false, {0xFFFFFF, 0xFFFFFF, 0xFBFBFC, 0xF5F5F6, 0xF5F5F7, 0x1D1D1F, 0x6E6E73, 0xFA2D48}, {10, 16, 34, 0.694444}, BarPlace::Bottom)},
    {"greenroom", "Greenroom", false,
     Row(true, {0x000000, 0x121212, 0x121212, 0x121212, 0x1F1F1F, 0xFFFFFF, 0xB3B3B3, 0x1ED760}, {8, 8, 8, 1}, BarPlace::Bottom),
     Row(true, {0x000000, 0x121212, 0x121212, 0x121212, 0x1F1F1F, 0xFFFFFF, 0xB3B3B3, 0x1ED760}, {8, 8, 8, 1}, BarPlace::Bottom)},
    {"artwork", "Artwork", false,
     Row(true, {0x873756, 0x4F3166, 0x4F3166, 0x4F3166, 0x5D4172, 0xF5F5F7, 0xB9B9C6, 0xF2A65A}, {10, 18, 18, 1}, BarPlace::Top),
     Row(true, {0x873756, 0x4F3166, 0x4F3166, 0x4F3166, 0x5D4172, 0xF5F5F7, 0xB9B9C6, 0xF2A65A}, {10, 18, 18, 1}, BarPlace::Top)},
    {"fluent", "Fluent", true,
     Row(true, {0x202020, 0x282828, 0x282828, 0x282828, 0x333333, 0xFFFFFF, 0xCECECE, 0x60CDFF}, {10, 8, 8, 1}, BarPlace::Centred),
     Row(false, {0xF3F3F3, 0xF9F9F9, 0xF9F9F9, 0xF9F9F9, 0xFDFDFD, 0x1A1A1A, 0x5F5F5F, 0x005FB8}, {10, 8, 8, 1}, BarPlace::Centred)},
};

}  // namespace

std::span<const FirstLook> FirstLooks() { return kLooks; }

SettingsChange FirstLookChange(const Settings& now, const FirstLook& look, bool systemDark) {
    return ThemeChange(now, std::string(look.theme), look.followsWindows && !systemDark ? "auto" : "");
}

}  // namespace ampify::theme
