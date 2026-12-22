#pragma once
// A theme's linear-gradient between two opaque colours, as a background without steps. Over a few hundred pixels, two
// dark colours are some ten levels of 8 bits apart, each a band as wide as a finger. This brush mixes the two and adds
// noise of less than one level in the same shader, before the rounding to 8 bits, so each pixel rounds up or down and
// the eye sees the colours between. The noise is tiled as in WinUI's AcrylicBrush. Composition rounds a gradient brush
// before an effect gets it, and an effect's result before it is laid on what is under it: hence the two colours apart,
// the gradient only as the share of each, and no see-through gradient here.

#if defined(AMPIFY_WITH_XAML)

#include <optional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.h>

#include "../../core/theme/properties.hpp"

namespace ampify::win {

struct GradientStopLook {
    winrt::Windows::UI::Color colour{};
    float offset = 0;
};

// `text` is the value the brush is made from (ValueKind::Gradient).
winrt::Microsoft::UI::Xaml::Media::Brush SmoothGradientBrush(const theme::GradientLine& line,
                                                             const GradientStopLook& from, const GradientStopLook& to,
                                                             const std::string& text);

// The value such a brush was made from, and its line as it was given; nothing for another brush.
std::optional<std::string> SmoothGradientText(const winrt::Microsoft::UI::Xaml::Media::Brush& brush);
std::optional<theme::GradientLine> SmoothGradientLine(const winrt::Microsoft::UI::Xaml::Media::Brush& brush);

// Eases its first colour to `colour` in `ms`. False for another brush.
bool RecolourSmoothGradient(const winrt::Microsoft::UI::Xaml::Media::Brush& brush, winrt::Windows::UI::Color colour, double ms);

// Moves its line, and sizes its noise to the screen's own pixels (`scale`: XamlRoot's). Nothing for another brush.
void PlaceSmoothGradient(const winrt::Microsoft::UI::Xaml::Media::Brush& brush, const theme::GradientLine& line, double scale);

// False where Composition draws no effects: XAML's own brush, steps and all, then paints the gradient.
bool SmoothGradientsDrawn() noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
