#pragma once
// One moving picture of `content: fluid` (fluid_background.*): a field, what the music does to it, its colours and the
// composition surface they are drawn into, for every element that asks for the same look. Interface thread only.

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <d3d11.h>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "../../core/audio/analysis.hpp"
#include "../../core/audio/bar_meter.hpp"
#include "../../core/theme/fluid_drive.hpp"
#include "../../core/theme/fluid_field.hpp"
#include "../../core/theme/fluid_look.hpp"

namespace ampify::win {

// What plays now, read once for every scene.
struct FluidMusic {
    bool playing = false;
    std::int64_t nowMs = 0;
    std::optional<audio::AnalysisFrame> frame;
    audio::BeatHit hit;
    std::optional<double> lufs;  // momentary loudness
};

class FluidScene {
public:
    using Clock = std::chrono::steady_clock;
    using Colours = std::function<theme::FluidPalette()>;

    // Goes on from `before`, a scene with another look, so that a setting changes the picture without starting it again.
    FluidScene(theme::FluidLook look, Colours colours, const FluidScene* before);
    ~FluidScene();
    FluidScene(const FluidScene&) = delete;
    FluidScene& operator=(const FluidScene&) = delete;

    const theme::FluidLook& Look() const { return m_look; }

    void Add(const winrt::Microsoft::UI::Xaml::Controls::Grid& grid,
             const winrt::Microsoft::UI::Composition::CompositionSurfaceBrush& brush);
    // False when `element` is not one of its own.
    bool Remove(const winrt::Microsoft::UI::Xaml::FrameworkElement& element);
    bool Empty() const { return m_hosts.empty(); }
    bool OnScreen() const;

    // The time between two pictures while it moves.
    std::chrono::milliseconds Frame() const;
    bool Due(Clock::time_point now) const { return now >= m_next; }
    // Moves on and draws when something changed; false when the picture stays. Throws once the graphics device is lost.
    bool Show(const winrt::com_ptr<ID3D11Device>& device, const FluidMusic& music, bool motion, Clock::time_point now);
    void LoseScreen() noexcept;

private:
    struct Host {
        winrt::Microsoft::UI::Xaml::Controls::Grid grid{nullptr};
        winrt::Microsoft::UI::Composition::CompositionSurfaceBrush brush{nullptr};
    };
    class Screen;

    bool Advance(const FluidMusic& music, bool motion, double seconds);

    theme::FluidLook m_look;
    Colours m_colours;
    std::vector<Host> m_hosts;
    theme::FluidField m_field;
    theme::FluidDrive m_drive;
    theme::FluidColours m_shown;
    theme::FluidPalette m_artwork, m_palette;  // the artwork's colours, and what the look makes of them
    bool m_dyed = false;                       // m_palette was made
    audio::BarMeter m_meter;
    std::unique_ptr<Screen> m_screen;
    Clock::time_point m_last{}, m_next{};
    bool m_drawn = false;
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
