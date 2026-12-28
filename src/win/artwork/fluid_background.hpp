#pragma once
// `content: fluid`: silk folds in the colours of the artwork, bent by the music (core/theme/fluid_drive.hpp). One field
// and one composition surface for every element that shows it, drawn 30 times a second while one is on screen and the
// music plays; otherwise the last picture stays and nothing is drawn. Interface thread only.

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "../../core/audio/bar_meter.hpp"
#include "../../core/theme/fluid_drive.hpp"
#include "../../core/theme/fluid_field.hpp"
#include "../player/presence_watch.hpp"

namespace ampify::win {

class FluidBackgrounds {
public:
    using Colours = std::function<theme::FluidPalette()>;

    FluidBackgrounds();
    ~FluidBackgrounds();
    FluidBackgrounds(const FluidBackgrounds&) = delete;
    FluidBackgrounds& operator=(const FluidBackgrounds&) = delete;

    // A new element named `name` that shows the fluid. `blur` goes from 0 to theme::kMaxFluidBlur, the last one asked
    // for every element; `colours` is asked at each frame for those of the song playing.
    winrt::Microsoft::UI::Xaml::FrameworkElement Make(const wchar_t* name, int blur, Colours colours);
    // The element left its panel: released here, and the graphics memory with the last one. Anything else is ignored.
    void Drop(const winrt::Microsoft::UI::Xaml::FrameworkElement& element);

private:
    using Clock = std::chrono::steady_clock;
    struct Host {
        winrt::Microsoft::UI::Xaml::Controls::Grid grid{nullptr};
        winrt::Microsoft::UI::Composition::CompositionSurfaceBrush brush{nullptr};
    };
    struct DeviceRequest;
    class Screen;

    void Tick();
    bool Advance(double seconds);
    bool Ready();
    void Draw();
    void LoseScreen(Clock::time_point now) noexcept;
    static winrt::fire_and_forget RequestDevice(std::shared_ptr<DeviceRequest> request);

    std::vector<Host> m_hosts;
    Colours m_colours;
    int m_blur = 0;
    std::unique_ptr<theme::FluidField> m_field;
    theme::FluidDrive m_drive;
    theme::FluidColours m_shown;
    audio::BarMeter m_meter;
    std::shared_ptr<DeviceRequest> m_request;
    std::unique_ptr<Screen> m_screen;
    Clock::time_point m_retry{};  // after a lost device
    Clock::time_point m_last{};
    bool m_drawn = false;
    // Once this is destroyed, maybe off the interface thread, a tick already queued does nothing.
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
    SeenTimer m_timer;
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
