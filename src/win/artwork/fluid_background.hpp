#pragma once
// `content: fluid`: folds in the colours of the artwork, bent by the music (core/theme/fluid_drive.hpp). One scene
// (fluid_scene.*) for the elements that ask for the same look, all drawn from one timer and one Direct3D device, only
// while they are on screen and the music plays; otherwise the last picture stays. Interface thread only.

#if defined(AMPIFY_WITH_XAML)

#include <functional>
#include <memory>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>

#include "../player/presence_watch.hpp"
#include "fluid_scene.hpp"

namespace ampify::win {

class FluidBackgrounds {
public:
    // `music`: what moves the folds; the song Apple Music plays without one.
    explicit FluidBackgrounds(std::function<FluidMusic()> music = {});
    ~FluidBackgrounds();
    FluidBackgrounds(const FluidBackgrounds&) = delete;
    FluidBackgrounds& operator=(const FluidBackgrounds&) = delete;

    // A new element named `name` that shows the fluid; `colours` is asked at each picture for those of the song playing.
    winrt::Microsoft::UI::Xaml::FrameworkElement Make(const wchar_t* name, const theme::FluidLook& look,
                                                      FluidScene::Colours colours);
    // The element left its panel: released here, with its scene and the graphics memory when it was the last one.
    // Anything else is ignored.
    void Drop(const winrt::Microsoft::UI::Xaml::FrameworkElement& element);

private:
    struct DeviceRequest;

    void Tick();
    bool Ready();
    static winrt::fire_and_forget RequestDevice(std::shared_ptr<DeviceRequest> request);

    std::function<FluidMusic()> m_music;
    std::vector<std::unique_ptr<FluidScene>> m_scenes;
    std::shared_ptr<DeviceRequest> m_request;
    FluidScene::Clock::time_point m_retry{};  // after a lost device
    bool m_hadDevice = false;
    // Once this is destroyed, maybe off the interface thread, a tick already queued does nothing.
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
    SeenTimer m_timer;
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
