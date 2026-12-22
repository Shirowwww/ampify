#include <windows.h>
#include <unknwn.h>
#include <shcore.h>
#include <shlwapi.h>
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include "gradient_brush.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include "../../core/theme/dither.hpp"
#include "../artwork/image_effects.hpp"

#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "shlwapi.lib")

namespace ampify::win {

namespace media = winrt::Microsoft::UI::Xaml::Media;
namespace comp = winrt::Microsoft::UI::Composition;
namespace streams = winrt::Windows::Storage::Streams;

namespace {

constexpr wchar_t kFrom[] = L"from";
constexpr wchar_t kTo[] = L"to";
constexpr wchar_t kShare[] = L"share";
constexpr wchar_t kNoise[] = L"noise";
constexpr float kNoiseSpan = 1.0f / 256;  // just under one level: a flat colour stays flat

struct __declspec(uuid("2f1f7a0e-58c5-4b0b-9a0c-6c3e8f0f7d21")) ISmoothGradient : ::IUnknown {
    virtual const std::string& Text() const noexcept = 0;
    virtual const theme::GradientLine& Line() const noexcept = 0;
    virtual void Place(const theme::GradientLine& line, double scale) = 0;
    virtual void Recolour(winrt::Windows::UI::Color colour, double ms) = 0;
};

// The noise and the effect are the same for every gradient of a thread: one compositor each. Never destroyed: the
// thread ends after its XAML.
struct Shared {
    comp::Compositor owner{nullptr};
    comp::CompositionEffectFactory factory{nullptr};
    media::LoadedImageSurface noise{nullptr};
};

const Shared& SharedFor(const comp::Compositor& compositor) {
    thread_local Shared& shared = *new Shared;
    if (shared.owner == compositor) return shared;
    const std::vector<std::uint8_t> file = theme::DitherBitmap();
    winrt::com_ptr<::IStream> bytes;
    bytes.attach(::SHCreateMemStream(file.data(), static_cast<UINT>(file.size())));
    if (!bytes) throw winrt::hresult_error(E_OUTOFMEMORY);
    streams::IRandomAccessStream stream{nullptr};
    winrt::check_hresult(::CreateRandomAccessStreamOverStream(bytes.get(), BSOS_DEFAULT, winrt::guid_of<streams::IRandomAccessStream>(),
                                                              winrt::put_abi(stream)));
    Shared made;
    made.noise = media::LoadedImageSurface::StartLoadFromStream(stream);
    auto input = [](const wchar_t* name) -> effects::Source { return comp::CompositionEffectSourceParameter(name); };
    effects::Effect mixed = effects::SourceOver({input(kFrom), effects::Masked(input(kTo), input(kShare)).as<effects::Source>()});
    made.factory = compositor.CreateEffectFactory(effects::WithNoise(mixed.as<effects::Source>(), input(kNoise), kNoiseSpan));
    made.owner = compositor;
    shared = std::move(made);
    return shared;
}

struct SmoothGradient : media::XamlCompositionBrushBaseT<SmoothGradient, ISmoothGradient> {
    SmoothGradient(const theme::GradientLine& line, const GradientStopLook& from, const GradientStopLook& to, std::string text)
        : m_line(line), m_placed(line), m_from(from), m_to(to), m_text(std::move(text)) {
        FallbackColor(to.colour);  // shown while it has no composition brush
    }

    const std::string& Text() const noexcept override { return m_text; }
    const theme::GradientLine& Line() const noexcept override { return m_line; }

    void Place(const theme::GradientLine& line, double scale) override {
        m_placed = line;
        m_scale = scale > 0 ? scale : 1;
        if (!m_share || !m_noise) return;
        m_noise.Scale({static_cast<float>(1 / m_scale), static_cast<float>(1 / m_scale)});
        m_share.StartPoint({static_cast<float>(line.x1), static_cast<float>(line.y1)});
        m_share.EndPoint({static_cast<float>(line.x2), static_cast<float>(line.y2)});
    }

    void Recolour(winrt::Windows::UI::Color colour, double ms) override {
        m_easedFrom = Now();
        m_from.colour = colour;
        m_easeStart = Clock::now();
        m_easeMs = ms;
        Ease();
    }

    void OnConnected() {
        if (CompositionBrush()) return;
        try {
            comp::Compositor compositor = media::CompositionTarget::GetCompositorForCurrentThread();
            m_first = compositor.CreateColorBrush(m_from.colour);
            Ease();
            m_share = compositor.CreateLinearGradientBrush();  // how much of the second colour, in its alpha
            m_share.ColorStops().Append(compositor.CreateColorGradientStop(m_from.offset, {0, 255, 255, 255}));
            m_share.ColorStops().Append(compositor.CreateColorGradientStop(m_to.offset, {255, 255, 255, 255}));
            const Shared& shared = SharedFor(compositor);
            m_noise = compositor.CreateSurfaceBrush(shared.noise);
            m_noise.Stretch(comp::CompositionStretch::None);  // its own size, from the corner: the effect repeats it
            m_noise.HorizontalAlignmentRatio(0);
            m_noise.VerticalAlignmentRatio(0);
            m_noise.BitmapInterpolationMode(comp::CompositionBitmapInterpolationMode::NearestNeighbor);
            Place(m_placed, m_scale);
            comp::CompositionEffectBrush brush = shared.factory.CreateBrush();
            brush.SetSourceParameter(kFrom, m_first);
            brush.SetSourceParameter(kTo, compositor.CreateColorBrush(m_to.colour));
            brush.SetSourceParameter(kShare, m_share);
            brush.SetSourceParameter(kNoise, m_noise);
            CompositionBrush(brush);
        } catch (...) {
            // No compositor on this thread, or the effect refused: the fallback colour paints the element.
        }
    }

    void OnDisconnected() {
        if (auto brush = CompositionBrush()) {
            CompositionBrush(nullptr);
            brush.Close();
        }
        m_share = nullptr;
        m_noise = nullptr;
        m_first = nullptr;
    }

private:
    using Clock = std::chrono::steady_clock;

    // How much of the easing is done, from 0 to 1.
    double Done() const {
        if (m_easeMs <= 0) return 1;
        return std::min(1.0, std::chrono::duration<double, std::milli>(Clock::now() - m_easeStart).count() / m_easeMs);
    }

    winrt::Windows::UI::Color Now() const {
        const double done = Done();
        auto mix = [done](std::uint8_t from, std::uint8_t to) {
            return static_cast<std::uint8_t>(std::lround(from + (to - from) * done));
        };
        const winrt::Windows::UI::Color &from = m_easedFrom, &to = m_from.colour;
        return {mix(from.A, to.A), mix(from.R, to.R), mix(from.G, to.G), mix(from.B, to.B)};
    }

    // Goes on from the colour it is at: WinUI disconnects the brush when another takes its place for an instant, as when
    // Apple Music sets the background and the theme's comes back, and its composition brush starts anew.
    void Ease() {
        if (!m_first) return;
        const double left = m_easeMs * (1 - Done());
        m_first.StopAnimation(L"Color");
        m_first.Color(Now());
        if (left < 1) return;
        comp::Compositor compositor = m_first.Compositor();
        comp::ColorKeyFrameAnimation ease = compositor.CreateColorKeyFrameAnimation();
        ease.InterpolationColorSpace(comp::CompositionColorSpace::Rgb);  // by hue otherwise: grey to navy went through purple
        ease.InsertKeyFrame(1.0f, m_from.colour, compositor.CreateLinearEasingFunction());
        ease.Duration(effects::Milliseconds(left));
        m_first.StartAnimation(L"Color", ease);
    }

    theme::GradientLine m_line;    // as the theme wrote it, for a square
    theme::GradientLine m_placed;  // fitted to the element
    GradientStopLook m_from;
    GradientStopLook m_to;
    std::string m_text;
    winrt::Windows::UI::Color m_easedFrom{};
    Clock::time_point m_easeStart{};
    double m_easeMs = 0;
    comp::CompositionColorBrush m_first{nullptr};
    comp::CompositionLinearGradientBrush m_share{nullptr};
    comp::CompositionSurfaceBrush m_noise{nullptr};
    double m_scale = 1;
};

winrt::com_ptr<ISmoothGradient> SmoothOf(const media::Brush& brush) {
    return brush ? brush.try_as<ISmoothGradient>() : nullptr;
}

}  // namespace

media::Brush SmoothGradientBrush(const theme::GradientLine& line, const GradientStopLook& from, const GradientStopLook& to,
                                 const std::string& text) {
    return winrt::make<SmoothGradient>(line, from, to, text);
}

bool RecolourSmoothGradient(const media::Brush& brush, winrt::Windows::UI::Color colour, double ms) {
    auto smooth = SmoothOf(brush);
    if (smooth) smooth->Recolour(colour, ms);
    return static_cast<bool>(smooth);
}

std::optional<std::string> SmoothGradientText(const media::Brush& brush) {
    auto smooth = SmoothOf(brush);
    return smooth ? std::optional<std::string>(smooth->Text()) : std::nullopt;
}

std::optional<theme::GradientLine> SmoothGradientLine(const media::Brush& brush) {
    auto smooth = SmoothOf(brush);
    return smooth ? std::optional<theme::GradientLine>(smooth->Line()) : std::nullopt;
}

void PlaceSmoothGradient(const media::Brush& brush, const theme::GradientLine& line, double scale) {
    if (auto smooth = SmoothOf(brush)) smooth->Place(line, scale);
}

bool SmoothGradientsDrawn() noexcept {
    try {
        return comp::CompositionCapabilities().AreEffectsSupported();
    } catch (...) {
        return false;
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
