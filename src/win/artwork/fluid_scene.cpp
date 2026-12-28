#if defined(AMPIFY_WITH_XAML)

#include "fluid_scene.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include <winrt/Microsoft.Graphics.DirectX.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.h>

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

struct Quality {
    SIZE size;
    std::chrono::milliseconds frame;
};
// By theme::FluidQuality: about 20, 30 and 60 pictures a second.
constexpr std::array<Quality, 3> kQualities{{{{640, 360}, std::chrono::milliseconds(50)},
                                             {{960, 540}, std::chrono::milliseconds(33)},
                                             {{1600, 900}, std::chrono::milliseconds(16)}}};
const Quality& QualityOf(const theme::FluidLook& look) { return kQualities[static_cast<std::size_t>(look.quality)]; }

// A timer never comes right on time: one a little early counts, or every second picture would be lost.
constexpr auto kEarly = std::chrono::milliseconds(5);

}  // namespace

// The composition surface the painter draws into.
class FluidScene::Screen {
public:
    Screen(const comp::Compositor& compositor, const winrt::com_ptr<ID3D11Device>& device, SIZE size)
        : m_painter(device, size) {
        winrt::check_hresult(compositor.as<ICompositorInteropAbi>()->CreateGraphicsDevice(device.get(), winrt::put_abi(m_graphics)));
        m_surface = m_graphics.CreateDrawingSurface(
            {static_cast<float>(size.cx), static_cast<float>(size.cy)},
            directx::DirectXPixelFormat::B8G8R8A8UIntNormalized, directx::DirectXAlphaMode::Premultiplied);
        m_interop = m_surface.as<IDrawingSurfaceInteropAbi>();
    }

    const comp::CompositionDrawingSurface& Surface() const { return m_surface; }

    void Draw(const theme::FluidField& field, const theme::FluidPalette& palette, const theme::FluidLook& look) {
        winrt::com_ptr<ID3D11Texture2D> texture;
        POINT corner{};
        winrt::check_hresult(m_interop->BeginDraw(nullptr, __uuidof(ID3D11Texture2D), texture.put_void(), &corner));
        try {
            m_painter.Draw(texture.get(), corner, field, palette, look);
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

FluidScene::FluidScene(theme::FluidLook look, Colours colours, const FluidScene* before)
    : m_look(std::move(look)), m_colours(std::move(colours)), m_meter(audio::AudioAnalyzer::kBands) {
    if (before) {
        m_field = before->m_field;
        m_drive = before->m_drive;
        m_shown = before->m_shown;
        m_meter = before->m_meter;
        m_last = before->m_last;
    }
    m_field.Become(m_look);
    m_drive.Become(m_look);
}

FluidScene::~FluidScene() = default;

void FluidScene::Add(const controls::Grid& grid, const comp::CompositionSurfaceBrush& brush) {
    if (m_screen) brush.Surface(m_screen->Surface());
    m_hosts.push_back({grid, brush});
}

bool FluidScene::Remove(const xaml::FrameworkElement& element) {
    return std::erase_if(m_hosts, [&](const Host& host) {
        if (host.grid != element) return false;
        try {
            xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host.grid, nullptr);
        } catch (...) {
            // Its window has closed: the visual went with it.
        }
        return true;
    }) > 0;
}

bool FluidScene::OnScreen() const {
    return std::any_of(m_hosts.begin(), m_hosts.end(), [](const Host& host) {
        if (!host.grid.IsLoaded()) return false;
        const auto root = host.grid.XamlRoot();
        return !root || root.IsHostVisible();
    });
}

std::chrono::milliseconds FluidScene::Frame() const { return QualityOf(m_look).frame; }

bool FluidScene::Show(const winrt::com_ptr<ID3D11Device>& device, const FluidMusic& music, bool motion, Clock::time_point now) {
    if (!m_screen) {
        m_screen = std::make_unique<Screen>(m_hosts.front().brush.Compositor(), device, QualityOf(m_look).size);
        for (const Host& host : m_hosts) host.brush.Surface(m_screen->Surface());
    }
    const double seconds = m_last == Clock::time_point{} ? 0 : std::chrono::duration<double>(now - m_last).count();
    m_last = now;
    m_next = now + Frame() - kEarly;
    const bool moved = Advance(music, motion, seconds);
    if (moved || !m_drawn) m_screen->Draw(m_field, m_shown.Shown(), m_look);
    m_drawn = true;
    return moved;
}

// Moves the field and its colours on. False when the picture is the same as before: paused and settled, or Windows'
// animation effects off, where a new song changes the colours at once and nothing else moves.
bool FluidScene::Advance(const FluidMusic& music, bool motion, double seconds) {
    theme::FluidPalette artwork = m_colours();
    if (!std::exchange(m_dyed, true) || artwork != m_artwork) {
        m_artwork = artwork;
        m_palette = theme::FluidPaletteFor(m_look, artwork);
    }
    const bool recoloured = m_shown.Follow(m_palette, !motion);
    if (!motion) return recoloured;
    m_meter.Update(music.frame ? &music.frame->bandsDb : nullptr, seconds);
    const theme::FluidForces forces = m_drive.Update(m_meter.Levels(), music.hit, music.nowMs, music.playing, seconds, music.lufs);
    const bool flows = !m_drive.Rests();
    if (flows) m_field.Step(forces, static_cast<float>(seconds));
    const bool fades = m_shown.Update(seconds, m_look.glide);
    return flows || fades || recoloured;
}

void FluidScene::LoseScreen() noexcept {
    m_screen = nullptr;
    m_drawn = false;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
