#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace ampify::theme {

// A colour as XAML stores it: alpha, red, green, blue, one byte each.
struct Argb {
    std::uint8_t a = 0xFF;
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    bool operator==(const Argb&) const = default;
};

// Accepts `#RGB`, `#RRGGBB` and `#AARRGGBB` (case-insensitive, `#` optional). Anything else gives nothing.
std::optional<Argb> ParseColor(std::string_view text);

// The text XAML expects for a colour: `#AARRGGBB`.
std::string ToXamlColor(Argb color);

// WCAG relative luminance, 0 (black) to 1 (white); the alpha is not counted.
double RelativeLuminance(Argb color);

// The WCAG luminance at which white and black text contrast equally: sqrt(1.05 * 0.05) - 0.05. Below it, white text
// reads better, so the background is dark.
inline constexpr double kDarkBelowLuminance = 0.1791;

// WCAG contrast ratio of two opaque colours, from 1 (the same) to 21 (black on white).
double ContrastRatio(Argb a, Argb b);

// `top` laid over `under` with `alpha` (0 to 1, the top colour's own alpha already counted in), as an opaque colour.
Argb Blend(Argb under, Argb top, double alpha);

// `color` as it is when it reads at least `minimum` (WCAG) on `background`, else mixed towards white on a dark
// background or black on a light one, by the least that reaches it: its hue shows, faded.
Argb ReadableOn(Argb color, Argb background, double minimum);

// Named colours of a theme, written `$name` in its rules. Names are case-insensitive.
class Palette {
public:
    // Returns false when the name is empty or already defined.
    bool Define(std::string_view name, Argb color);
    // Defines the name, or replaces the colour it had.
    void Set(std::string_view name, Argb color);
    void Remove(std::string_view name);
    std::optional<Argb> Find(std::string_view name) const;

private:
    std::map<std::string, Argb> m_colors;  // keys are lowercase
};

}  // namespace ampify::theme
