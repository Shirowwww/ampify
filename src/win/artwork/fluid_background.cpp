#if defined(AMPIFY_WITH_XAML)

#include "fluid_background.hpp"

#include <algorithm>
#include <atomic>
#include <optional>
#include <utility>

#include <winrt/Microsoft.Graphics.DirectX.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.h>

#include "../../core/audio/analysis.hpp"
#include "../../core/player/now_playing.hpp"
#include "../../core/theme/tree.hpp"
#include "../audio/audio_sharing.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "fluid_painter.hpp"

// Microsoft.UI.Composition.Interop.h of the Windows App SDK, which the build does not download: the same layout and ids.
struct __declspec(uuid("FAB19398-6D19-4D8A-B752-8F096C396069")) ICompositorInteropAbi : ::IUnknown {
    virtual HRESULT __stdcall CreateGraphicsDevice(::IUnknown* device, void** result) = 0;
};
struct __declspec(uuid("2D6355C2-AD57-4EAE-92E4-4C3EFF65D578")) IDrawingSurfaceInteropAbi : ::IUnknown {
    virtual HRESULT __stdcall BeginDraw(const RECT* update, REFIID iid, void** object, POINT* offset) = 0;
    virtual HRESULT __stdcall EndDraw() = 0;
    virtual HRESULT __stdcall Resize(SIZE size) = 0;
    virtual HRESULT __stdcall Scroll(const RECT* scroll, const RECT* clip, int x, int y) = 0;
    virtual HRESULT __stdcall ResumeDraw() = 0;
    virtual HRESULT __stdcall SuspendDraw() = 0;
};

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace comp = winrt::Microsoft::UI::Composition;
namespace directx = winrt::Microsoft::Graphics::DirectX;

constexpr auto kFrame = std::chrono::milliseconds(33);
constexpr auto kIdle = std::chrono::milliseconds(250);  // nothing moves: only looks for what starts it again
constexpr auto kRetry = std::chrono::seconds(5);
constexpr size_t kBands = audio::AudioAnalyzer::kBands;

bool OnScreen(const controls::Grid& grid) {
    if (!grid.IsLoaded()) return false;
    const auto root = grid.XamlRoot();
    return !root || root.IsHostVisible();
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

// The composition surface the painter draws into.
class FluidBackgrounds::Screen {
public:
    Screen(const comp::Compositor& compositor, const winrt::com_ptr<ID3D11Device>& device) : m_painter(device) {
        winrt::check_hresult(compositor.as<ICompositorInteropAbi>()->CreateGraphicsDevice(device.get(), winrt::put_abi(m_graphics)));
        m_surface = m_graphics.CreateDrawingSurface(
            {static_cast<float>(FluidPainter::kWidth), static_cast<float>(FluidPainter::kHeight)},
            directx::DirectXPixelFormat::B8G8R8A8UIntNormalized, directx::DirectXAlphaMode::Premultiplied);
        m_interop = m_surface.as<IDrawingSurfaceInteropAbi>();
    }

    const comp::CompositionDrawingSurface& Surface() const { return m_surface; }

    void Draw(const theme::FluidField& field, const theme::FluidPalette& palette, float blur) {
        winrt::com_ptr<ID3D11Texture2D> texture;
        POINT corner{};
        winrt::check_hresult(m_interop->BeginDraw(nullptr, __uuidof(ID3D11Texture2D), texture.put_void(), &corner));
        try {
            m_painter.Draw(texture.get(), corner, field, palette, blur);
        } catch (...) {
            m_interop->EndDraw();  // a surface left open refuses every later drawing of its device
            throw;
        }
        winrt::check_hresult(m_interop->EndDraw());
    }

private:
    FluidPainter m_painter;
    comp::CompositionGraphicsDevice m_graphics{nullptr};
    comp::CompositionDrawingSurface m_surface{nullptr};
    winrt::com_ptr<IDrawingSurfaceInteropAbi> m_interop;
};

FluidBackgrounds::FluidBackgrounds() : m_meter(kBands) {}
FluidBackgrounds::~FluidBackgrounds() = default;

xaml::FrameworkElement FluidBackgrounds::Make(const wchar_t* name, int blur, Colours colours) {
    controls::Grid grid;
    grid.Name(name);
    grid.IsHitTestVisible(false);
    xaml::Automation::AutomationProperties::SetAccessibilityView(grid, xaml::Automation::Peers::AccessibilityView::Raw);
    comp::Compositor compositor = xaml::Hosting::ElementCompositionPreview::GetElementVisual(grid).Compositor();
    if (!compositor) return nullptr;
    comp::CompositionSurfaceBrush brush = compositor.CreateSurfaceBrush();
    brush.Stretch(comp::CompositionStretch::UniformToFill);
    brush.BitmapInterpolationMode(comp::CompositionBitmapInterpolationMode::Linear);
    if (m_screen) brush.Surface(m_screen->Surface());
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
    m_colours = std::move(colours);
    if (std::exchange(m_blur, blur) != blur) m_drawn = false;  // drawn again even while the music is paused
    if (!m_field) m_field = std::make_unique<theme::FluidField>();
    m_hosts.push_back({grid, brush});
    if (!m_timer.Wanted()) {
        m_last = Clock::now();
        m_timer.Run(kFrame, [this, alive = std::weak_ptr<int>(m_alive)] {
            if (alive.lock()) Tick();
        });
    }
    return grid;
}

void FluidBackgrounds::Drop(const xaml::FrameworkElement& element) {
    if (!element) return;
    std::erase_if(m_hosts, [&](const Host& host) {
        if (host.grid != element) return false;
        try {
            xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host.grid, nullptr);
        } catch (...) {
            // Its window has closed: the visual went with it.
        }
        return true;
    });
    if (!m_hosts.empty()) return;
    m_timer.Stop();
    m_screen = nullptr;
    m_request = nullptr;
    m_field = nullptr;
    m_drawn = false;
}

void FluidBackgrounds::Tick() {
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - m_last).count();
    m_last = now;
    if (now < m_retry || std::none_of(m_hosts.begin(), m_hosts.end(), [](const Host& host) { return OnScreen(host.grid); })) {
        m_timer.Interval(kIdle);
        return;
    }
    try {
        if (!Ready()) return;
        const bool moved = Advance(seconds);
        m_timer.Interval(moved ? kFrame : kIdle);
        if (moved || !m_drawn) Draw();
    } catch (...) {
        LoseScreen(now);  // the graphics device was taken back (a driver updated or restarted): made again shortly
    }
}

// The device once it is made, then the surface every element shows. A PC without a device is not asked again.
bool FluidBackgrounds::Ready() {
    if (m_screen) return true;
    if (!m_request) {
        m_request = std::make_shared<DeviceRequest>();
        RequestDevice(m_request);
    }
    if (!m_request->done) return false;
    if (!m_request->device) {
        m_timer.Stop();
        return false;
    }
    m_screen = std::make_unique<Screen>(m_hosts.front().brush.Compositor(), m_request->device);
    for (const Host& host : m_hosts) host.brush.Surface(m_screen->Surface());
    return true;
}

// Moves the field and its colours on. False when the picture is the same as before: paused and settled, or Windows'
// animation effects off, where a new song changes the colours at once and nothing else moves.
bool FluidBackgrounds::Advance(double seconds) {
    const bool motion = MotionAllowed();
    const bool recoloured = m_shown.Follow(m_colours(), !motion || !m_drawn);
    if (!motion) return recoloured;
    const bool playing = CurrentNowPlaying().playing;
    const std::int64_t nowMs = SharedAudioNowMs();
    std::optional<audio::AnalysisFrame> frame;
    audio::BeatHit hit;
    if (audio::SharedAudio* block = playing ? SharedAudioBlock() : nullptr) {
        audio::DemandShared(*block, nowMs);
        audio::SharedAudioReading reading;
        if (audio::ReadShared(*block, nowMs, reading)) frame = std::move(reading.frame);
        hit = audio::ReadSharedBeat(*block);
    }
    m_meter.Update(frame ? &frame->bandsDb : nullptr, seconds);
    const theme::FluidForces forces = m_drive.Update(m_meter.Levels(), hit, nowMs, playing, seconds);
    const bool flows = !m_drive.Rests();
    if (flows) m_field->Step(forces, static_cast<float>(seconds));
    const bool fades = m_shown.Update(seconds);
    return flows || fades || recoloured;
}

void FluidBackgrounds::Draw() {
    m_screen->Draw(*m_field, m_shown.Shown(), static_cast<float>(m_blur) / theme::kMaxFluidBlur);
    m_drawn = true;
}

void FluidBackgrounds::LoseScreen(Clock::time_point now) noexcept {
    m_screen = nullptr;
    m_request = nullptr;
    m_drawn = false;
    m_retry = now + kRetry;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
