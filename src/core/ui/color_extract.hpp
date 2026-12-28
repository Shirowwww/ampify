#pragma once

// Colours of an image, for Ampify.color.extract (the counterpart of Spicetify's colorExtractor). Median cut over the
// pixels, then a choice of swatches by lightness and saturation, as Android's Palette and node-vibrant do.
// Pure C++: the caller hands an RGBA buffer, already in memory.

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ampify {

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;

    bool operator==(const Rgb& other) const { return r == other.r && g == other.g && b == other.b; }
    std::string Hex() const;
};

// WCAG relative luminance, 0 (black) to 1 (white).
double RelativeLuminance(const Rgb& color);

struct Swatch {
    Rgb color;
    size_t population = 0;  // pixels the colour stands for, among those sampled
};

// The keys of Spicetify's colorExtractor, always all filled. When no colour of the image fits a key, the key gets
// a colour derived from the most prominent one.
struct ExtractedColors {
    Rgb prominent;            // PROMINENT: the most common colour
    Rgb vibrant;              // VIBRANT
    Rgb darkVibrant;          // DARK_VIBRANT
    Rgb lightVibrant;         // LIGHT_VIBRANT
    Rgb desaturated;          // DESATURATED (muted)
    Rgb vibrantNonAlarming;   // VIBRANT_NON_ALARMING: vibrant, but not a warning red
    std::vector<Swatch> palette;  // the median-cut colours, most common first
};

// `rgba` holds width * height * 4 bytes, row by row. Pixels with alpha below 128 are ignored. `maxColors` bounds
// the palette (2..64). Empty when the size does not match or no pixel is opaque.
std::optional<ExtractedColors> ExtractColors(const uint8_t* rgba, size_t size, size_t width, size_t height,
                                             size_t maxColors = 16);

// The same from BGRA with premultiplied alpha, as XAML's RenderTargetBitmap hands its pixels.
std::optional<ExtractedColors> ExtractColorsFromBgra(const uint8_t* bgra, size_t size, size_t width, size_t height,
                                                     size_t maxColors = 16);

// The theme variables of an artwork: art-1 its most common colour, art-2 its vibrant one, art-3 its dark vibrant one
// (for backgrounds), and art-text black or white, whichever reads best on art-1. Values are "#rrggbb"; art-1-hex,
// art-2-hex and art-3-hex hold the same without "#", for a colour with an alpha.
std::map<std::string, std::string> ArtworkVariables(const ExtractedColors& colors);

// An album's panel in its own colours, as iTunes 11 opened an album: the artwork's most common colour behind, and for
// the text the most common of its colours that reads on it at 7:1, or else black or white, whichever reads better.
struct AlbumColors {
    Rgb background;
    Rgb text;
};
AlbumColors AlbumPanelColors(const ExtractedColors& colors);

}  // namespace ampify
