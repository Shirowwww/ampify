// Written against the C++/WinRT projection of the Windows App SDK, like xaml_backend.cpp.

#if defined(AMPIFY_WITH_XAML)

#include "artwork_mover.hpp"

#include <cmath>
#include <utility>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/player/now_playing.hpp"
#include "../../core/theme/glass.hpp"
#include "../audio/audio_sharing.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/xaml_ending.hpp"

namespace ampify::win {

namespace {

namespace composition = winrt::Microsoft::UI::Composition;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;
using Milliseconds = std::chrono::duration<double, std::milli>;

constexpr wchar_t kStartingValue[] = L"this.StartingValue";
constexpr double kWatchMs = 100;
constexpr double kJumpMs = 400;  // the player's position this far from where it should be: a seek, or a stall

winrt::Windows::Foundation::TimeSpan Span(double ms) {
    return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(Milliseconds(ms));
}

composition::CompositionEasingFunction EasingOf(const composition::Compositor& compositor,
                                                const theme::EasingCurve& curve) {
    return compositor.CreateCubicBezierEasingFunction(
        float2(static_cast<float>(curve[0]), static_cast<float>(curve[1])),
        float2(static_cast<float>(curve[2]), static_cast<float>(curve[3])));
}

// One animation of `frames`, from the value on screen. It leaves that value when another replaces it.
template <class Animation, class ValueOf>
Animation Fill(Animation animation, const composition::Compositor& compositor, const theme::ArtworkTimeline& frames,
               const wchar_t* target, ValueOf valueOf) {
    const double length = frames.back().atMs;
    animation.InsertExpressionKeyFrame(0.0f, kStartingValue);
    for (const theme::ArtworkKey& frame : frames) {
        animation.InsertKeyFrame(static_cast<float>(frame.atMs / length), valueOf(frame.pose),
                                 EasingOf(compositor, frame.easing));
    }
    animation.Duration(Span(length));
    animation.StopBehavior(composition::AnimationStopBehavior::LeaveCurrentValue);
    animation.Target(target);
    return animation;
}

void CentreOn(const xaml::FrameworkElement& layer) {
    layer.CenterPoint({static_cast<float>(layer.ActualWidth() / 2), static_cast<float>(layer.ActualHeight() / 2), 0.0f});
}

bool MayMove() {
    return MotionAllowed() && theme::CurrentGlassLevel() != theme::GlassLevel::Eco;
}

}  // namespace

ArtworkMover::~ArtworkMover() {
    if (m_listener) theme::ProcessArtworkMotion().Unlisten(m_listener);
}

void ArtworkMover::Attach(theme::NodeId id, const controls::Grid& layer) {
    layer.SizeChanged([](const IInspectable& sender, const xaml::SizeChangedEventArgs&) noexcept {
        try {
            CentreOn(sender.as<xaml::FrameworkElement>());
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    m_layers.insert_or_assign(id, layer);
    if (m_listener) return;
    std::weak_ptr<bool> alive = m_alive;
    m_listener = theme::ProcessArtworkMotion().Listen([this, alive, queue = layer.DispatcherQueue()] {
        TryEnqueueUi(queue, [this, alive] {
            if (!alive.expired()) Take();
        });
    });
}

void ArtworkMover::Forget(theme::NodeId id) {
    if (m_layers.erase(id) == 0 || !m_layers.empty()) return;
    theme::ProcessArtworkMotion().Unlisten(std::exchange(m_listener, 0));
    m_timer.Stop();
    m_moved = false;
}

void ArtworkMover::Take() {
    const theme::ArtworkMotion::Order order = theme::ProcessArtworkMotion().Current();
    if (order.serial == m_taken || m_layers.empty()) return;
    m_taken = order.serial;
    const NowPlaying now = CurrentNowPlaying();
    if (order.timeline.empty() || !now.moving || !MayMove() || !InterfacePresence().Seen()) {
        Rest();
        return;
    }
    const double late = Milliseconds(std::chrono::steady_clock::now() - order.at).count();
    m_lookedMs = SharedAudioNowMs();
    m_positionMs = now.PositionAt(m_lookedMs);
    m_returning = false;
    Play(theme::ArtworkFrames(order.timeline, late));
}

void ArtworkMover::Play(const theme::ArtworkTimeline& frames) {
    m_moved = true;
    m_until = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                     Milliseconds(frames.back().atMs + kWatchMs));
    for (const auto& [id, layer] : m_layers) {
        try {
            CentreOn(layer);
            const composition::Compositor compositor = xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
            layer.StartAnimation(Fill(compositor.CreateVector3KeyFrameAnimation(), compositor, frames, L"Scale",
                                      [](const theme::ArtworkPose& pose) {
                                          const float scale = static_cast<float>(pose.scale);
                                          return float3(scale, scale, 1.0f);
                                      }));
            layer.StartAnimation(Fill(compositor.CreateVector3KeyFrameAnimation(), compositor, frames, L"Translation",
                                      [](const theme::ArtworkPose& pose) {
                                          return float3(static_cast<float>(pose.x), static_cast<float>(pose.y), 0.0f);
                                      }));
            layer.StartAnimation(Fill(compositor.CreateScalarKeyFrameAnimation(), compositor, frames, L"Rotation",
                                      [](const theme::ArtworkPose& pose) { return static_cast<float>(pose.rotate); }));
        } catch (...) {
            // A layer torn down meanwhile stays where it is; the others move.
        }
    }
    m_timer.Run(Span(kWatchMs), [this] { Watch(); });
}

void ArtworkMover::Rest() {
    if (!m_moved || m_returning) return;
    m_returning = true;
    Play(theme::ArtworkFrames({}, 0));
}

// The end leaves every layer at rest: nothing of ours runs any more.
void ArtworkMover::Still() {
    m_timer.Stop();
    m_moved = false;
    m_returning = false;
}

void ArtworkMover::Watch() {
    if (std::chrono::steady_clock::now() >= m_until) {
        Still();
        return;
    }
    if (m_returning) return;
    const NowPlaying now = CurrentNowPlaying();
    const std::int64_t nowMs = SharedAudioNowMs();
    const std::int64_t position = now.PositionAt(nowMs);
    const double expected = static_cast<double>(m_positionMs) + static_cast<double>(nowMs - m_lookedMs) * now.rate;
    m_positionMs = position;
    m_lookedMs = nowMs;
    if (!now.moving || std::abs(static_cast<double>(position) - expected) > kJumpMs) Rest();
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
