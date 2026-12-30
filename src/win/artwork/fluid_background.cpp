#if defined(AMPIFY_WITH_XAML)

#include "fluid_background.hpp"

#include <algorithm>
#include <atomic>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.h>

#include "../../core/player/now_playing.hpp"
#include "../audio/audio_sharing.hpp"
#include "../xaml/xaml_chrome.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace comp = winrt::Microsoft::UI::Composition;

constexpr auto kIdle = std::chrono::milliseconds(250);  // nothing moves: only looks for what starts it again
constexpr auto kRetry = std::chrono::seconds(5);

FluidMusic ReadMusic() {
    FluidMusic music;
    music.playing = CurrentNowPlaying().playing;
    music.nowMs = SharedAudioNowMs();
    if (audio::SharedAudio* block = music.playing ? SharedAudioBlock() : nullptr) {
        audio::DemandShared(*block, music.nowMs);
        audio::SharedAudioReading reading;
        if (audio::ReadShared(*block, music.nowMs, reading)) {
            music.frame = std::move(reading.frame);
            music.lufs = reading.loudness.momentary;
        }
        music.hit = audio::ReadSharedBeat(*block);
    }
    return music;
}

}  // namespace

// The Direct3D device, made on a pool thread: it takes 0.2 s, too long for the interface. The request alone is shared
// with that thread, so it may finish after the background is gone.
struct FluidBackgrounds::DeviceRequest {
    winrt::com_ptr<ID3D11Device> device;  // read once `done`
    std::atomic<bool> done{false};
};

winrt::fire_and_forget FluidBackgrounds::RequestDevice(std::shared_ptr<DeviceRequest> request) {
    try {
        co_await winrt::resume_background();
        // Hardware only: drawn by the processor, the picture would cost more than it is worth.
        winrt::com_ptr<ID3D11Device> device;
        if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                        nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, nullptr))) {
            // The compositor uses it too, from its own thread.
            if (auto guarded = device.try_as<ID3D10Multithread>()) guarded->SetMultithreadProtected(TRUE);
            request->device = device;
        }
    } catch (...) {
        // No device: the element stays empty over its panel's background.
    }
    request->done = true;
}

FluidBackgrounds::FluidBackgrounds(std::function<FluidMusic()> music) : m_music(music ? std::move(music) : ReadMusic) {}
FluidBackgrounds::~FluidBackgrounds() = default;

xaml::FrameworkElement FluidBackgrounds::Make(const wchar_t* name, const theme::FluidLook& look, FluidScene::Colours colours) {
    controls::Grid grid;
    grid.Name(name);
    grid.IsHitTestVisible(false);
    xaml::Automation::AutomationProperties::SetAccessibilityView(grid, xaml::Automation::Peers::AccessibilityView::Raw);
    comp::Compositor compositor = xaml::Hosting::ElementCompositionPreview::GetElementVisual(grid).Compositor();
    if (!compositor) return nullptr;
    comp::CompositionSurfaceBrush brush = compositor.CreateSurfaceBrush();
    brush.Stretch(comp::CompositionStretch::UniformToFill);
    brush.BitmapInterpolationMode(comp::CompositionBitmapInterpolationMode::Linear);
    comp::SpriteVisual sprite = compositor.CreateSpriteVisual();
    sprite.Brush(brush);
    xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(grid, sprite);
    grid.SizeChanged([sprite](auto&&, xaml::SizeChangedEventArgs const& change) noexcept {
        try {
            sprite.Size({change.NewSize().Width, change.NewSize().Height});
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    auto same = std::find_if(m_scenes.begin(), m_scenes.end(), [&](const auto& scene) { return scene->Look() == look; });
    if (same == m_scenes.end()) {
        const FluidScene* before = m_scenes.empty() ? nullptr : m_scenes.back().get();
        m_scenes.push_back(std::make_unique<FluidScene>(look, std::move(colours), before));
        same = std::prev(m_scenes.end());
    }
    (*same)->Add(grid, brush);
    if (!m_timer.Wanted()) {
        m_timer.Run((*same)->Frame(), [this, alive = std::weak_ptr<int>(m_alive)] {
            if (alive.lock()) Tick();
        });
    } else {
        m_timer.Interval((*same)->Frame());
    }
    return grid;
}

void FluidBackgrounds::Drop(const xaml::FrameworkElement& element) {
    if (!element) return;
    std::erase_if(m_scenes, [&](const auto& scene) { return scene->Remove(element) && scene->Empty(); });
    if (!m_scenes.empty()) return;
    m_timer.Stop();
    m_request = nullptr;
}

// At the pace of the fastest scene that moves; the others skip the pictures they do not need.
void FluidBackgrounds::Tick() {
    const auto now = FluidScene::Clock::now();
    std::chrono::milliseconds wait = kIdle;
    try {
        if (now >= m_retry && Ready()) {
            const bool motion = MotionAllowed();
            std::optional<FluidMusic> music;
            for (const auto& scene : m_scenes) {
                if (!scene->OnScreen()) continue;
                if (!scene->Due(now)) {
                    wait = std::min(wait, scene->Frame());
                    continue;
                }
                if (!music) music = m_music();
                if (scene->Show(m_request->device, *music, motion, now)) wait = std::min(wait, scene->Frame());
            }
        } else if (m_request && !m_request->done) {
            wait = std::chrono::milliseconds(33);
        }
    } catch (...) {
        // The graphics device was taken back (a driver updated or restarted): made again shortly.
        for (const auto& scene : m_scenes) scene->LoseScreen();
        m_request = nullptr;
        m_retry = now + kRetry;
    }
    m_timer.Interval(wait);
}

// True once the device is made. A PC that never had one is not asked again until every element is gone. One that had is asked
// until it comes back: a driver being installed can refuse the first try.
bool FluidBackgrounds::Ready() {
    if (m_request && m_request->done && !m_request->device && m_hadDevice) {
        m_request = nullptr;
        m_retry = FluidScene::Clock::now() + kRetry;
        return false;
    }
    if (!m_request) {
        m_request = std::make_shared<DeviceRequest>();
        RequestDevice(m_request);
    }
    const bool ready = m_request->done && m_request->device;
    m_hadDevice = m_hadDevice || ready;
    return ready;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
