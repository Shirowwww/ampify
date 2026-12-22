#pragma once
// The Direct2D effects Ampify's image effects are built from, described as Composition's effect factories read them
// (what Win2D's effect classes describe; Win2D is not loaded in Apple Music, and the Windows App SDK ships none of
// these). Shared by `filter` (element_blur.*) and the liquid glass backdrop (glass_brush.*): one description of each
// effect, one easing curve, so both animate alike.

#if defined(AMPIFY_WITH_XAML)

#include <cstdint>
#include <vector>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Effects.h>

#include "../../core/theme/color_matrix.hpp"

namespace ampify::win::effects {

using Source = winrt::Windows::Graphics::Effects::IGraphicsEffectSource;
using Effect = winrt::Windows::Graphics::Effects::IGraphicsEffect;

// The animatable amount of GaussianBlur, as a brush's property: "Blur.BlurAmount".
inline constexpr wchar_t kBlurAmount[] = L"Blur.BlurAmount";

// Direct2D's Gaussian blur of `source`, named "Blur", its edges hard (the edges blur with what is inside).
Effect GaussianBlur(Source source);

// Direct2D's colour matrix on `source`: `matrix` is fixed when the factory compiles it (Composition animates no 5x4
// matrix), so a change of colours is a new brush, crossfaded.
Effect ColorMatrixOf(Source source, const theme::ColorMatrix& matrix);

// Direct2D's composite of `sources`, each drawn over the ones before it.
Effect SourceOver(std::vector<Source> sources);

// `picture` with `noise`, an opaque tile repeated over it, added: `strength` is the span of the noise, from 0 to 1, and
// its middle leaves the picture as it is. Both opaque: Composition cuts a colour above its own opacity.
Effect WithNoise(Source picture, Source noise, float strength);

// `source` where `mask` is opaque, fading with it.
Effect Masked(Source source, Source mask);

// A picture file held in memory (theme::DitherBitmap, theme::GlassEdgeBitmap), as a surface a brush can draw. It loads
// in the background and shows nothing until then.
winrt::Microsoft::UI::Xaml::Media::LoadedImageSurface SurfaceFrom(const std::vector<std::uint8_t>& file);

// The curve of every easing of an image effect, the same as Ampify's other transitions start fast and settle.
winrt::Microsoft::UI::Composition::CompositionEasingFunction EaseOut(const winrt::Microsoft::UI::Composition::Compositor& compositor);

winrt::Windows::Foundation::TimeSpan Milliseconds(double ms);

}  // namespace ampify::win::effects

#endif  // AMPIFY_WITH_XAML
