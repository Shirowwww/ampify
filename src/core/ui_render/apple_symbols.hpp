#pragma once

// The symbols of Apple Music's own icon font that draw the same thing as the Segoe Fluent Icons glyphs elements use.
// Apple draws every icon of its interface with that font, rounder and heavier than Segoe's: a glyph of Segoe beside them
// looked thin and out of line. Elements keep giving Segoe's code points (docs/extensions/api.md); only the drawing changes.

#include <algorithm>
#include <iterator>

namespace ampify::uirender {

struct AppleSymbol {
    char32_t segoe;
    char32_t apple;
};

// Sorted by Segoe's code point.
inline constexpr AppleSymbol kAppleSymbols[] = {
    {0xE706, 0x1001AD},  // Brightness
    {0xE708, 0x1001B9},  // QuietHours
    {0xE710, 0x10017C},  // Add
    {0xE711, 0x100184},  // Cancel
    {0xE712, 0x100360},  // More
    {0xE713, 0x10035F},  // Settings
    {0xE718, 0x1003A6},  // Pin
    {0xE720, 0x1002B0},  // Microphone
    {0xE721, 0x1002AB},  // Search
    {0xE72C, 0x100148},  // Refresh
    {0xE72D, 0x100202},  // Share
    {0xE733, 0x10037C},  // Blocked
    {0xE734, 0x1002C2},  // FavoriteStar
    {0xE735, 0x1002C3},  // FavoriteStarFill
    {0xE73E, 0x100185},  // CheckMark
    {0xE73F, 0x10014B},  // BackToWindow
    {0xE740, 0x10014A},  // FullScreen
    {0xE74D, 0x100211},  // Delete
    {0xE74F, 0x1002A2},  // Mute
    {0xE767, 0x1002A6},  // Volume
    {0xE768, 0x100284},  // Play
    {0xE769, 0x100286},  // Pause
    {0xE774, 0x1001AA},  // Globe
    {0xE77A, 0x1003A8},  // Unpin
    {0xE787, 0x100249},  // Calendar
    {0xE790, 0x100765},  // Color
    {0xE7F5, 0x10074E},  // Speakers
    {0xE7F6, 0x100448},  // Headphone
    {0xE823, 0x10042B},  // Recent
    {0xE892, 0x10028A},  // Previous
    {0xE893, 0x10028C},  // Next
    {0xE896, 0x100144},  // Download
    {0xE8A0, 0x1003DB},  // OpenPane
    {0xE8A4, 0x10025E},  // Bookmarks
    {0xE8AF, 0x100769},  // Remote
    {0xE8B1, 0x10029D},  // Shuffle
    {0xE8CB, 0x10012C},  // Sort
    {0xE8D6, 0x10046A},  // Audio
    {0xE8ED, 0x10029F},  // RepeatOne
    {0xE8EE, 0x10029E},  // RepeatAll
    {0xE8FD, 0x1002F2},  // BulletedList
    {0xE916, 0x10042F},  // Stopwatch
    {0xE946, 0x100174},  // Info
    {0xE9E9, 0x100306},  // Equalizer
    {0xEB51, 0x1002B4},  // Heart
    {0xEB52, 0x1002B5},  // HeartFill
    {0xEC4A, 0x10037E},  // SpeedHigh
};

// Apple's symbol for a glyph of Segoe Fluent Icons, 0 when it has none.
constexpr char32_t AppleSymbolOf(char32_t segoe) {
    const auto* at = std::lower_bound(std::begin(kAppleSymbols), std::end(kAppleSymbols), segoe,
                                      [](const AppleSymbol& symbol, char32_t code) { return symbol.segoe < code; });
    return at != std::end(kAppleSymbols) && at->segoe == segoe ? at->apple : 0;
}

// How far down its line box a glyph's middle stands, as a share of the font size: Apple's symbols are centred on the
// capitals of the text they stand in (ascent 0.952, capitals 0.704), a glyph of Segoe fills its box.
inline constexpr double kAppleSymbolMiddle = 0.6;
inline constexpr double kSegoeGlyphMiddle = 0.5;

}  // namespace ampify::uirender
