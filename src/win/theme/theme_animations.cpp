// Written against the C++/WinRT projection of the Windows App SDK, like xaml_backend.cpp.

#if defined(AMPIFY_WITH_XAML)

#include "theme_animations.hpp"
#include "../xaml/xaml_ending.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <set>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/player/now_playing.hpp"
#include "../../core/theme/animation.hpp"
#include "../audio/audio_sharing.hpp"
#include "../player/beat_source.hpp"

namespace ampify::win {

namespace {

namespace th = ampify::theme;
namespace composition = winrt::Microsoft::UI::Composition;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace media = winrt::Microsoft::UI::Xaml::Media;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;
using Channel = th::AnimationTrack::Channel;

constexpr wchar_t kStartingValue[] = L"this.StartingValue";
// Steps a second of an endless animation: smooth for a slow turn or a pulse, a fraction of what a 240 Hz screen draws.
constexpr double kLoopFps = 30;
constexpr double kBeatPollMs = 16;  // how often a new hit is looked for: the sound gives most of them ahead
constexpr double kDrawnBeatMs = 9.5;  // at least, between two steps on the screen's frames: 60 to 100 a second, evenly
constexpr double kHiddenCheckMs = 500;  // how often a hidden or minimized window is looked at again

winrt::Windows::Foundation::TimeSpan Span(double ms) {
    return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double, std::milli>(ms));
}

const wchar_t* TargetOf(Channel channel) {
    switch (channel) {
        case Channel::Scale: return L"Scale";
        case Channel::Rotation: return L"Rotation";
        case Channel::Translation: return L"Translation";
        case Channel::Opacity:
        case Channel::Background:  // never built for the compositor: it is stepped
            break;
    }
    return L"Opacity";
}

// The brush an element draws its background with, for the kinds of element that have one.
media::Brush BackgroundBrush(const xaml::UIElement& element) {
    if (auto control = element.try_as<controls::Control>()) return control.Background();
    if (auto panel = element.try_as<controls::Panel>()) return panel.Background();
    if (auto border = element.try_as<controls::Border>()) return border.Background();
    if (auto presenter = element.try_as<controls::ContentPresenter>()) return presenter.Background();
    return nullptr;
}

bool SetBackgroundBrush(const xaml::UIElement& element, const media::Brush& brush) {
    if (auto control = element.try_as<controls::Control>()) { control.Background(brush); return true; }
    if (auto panel = element.try_as<controls::Panel>()) { panel.Background(brush); return true; }
    if (auto border = element.try_as<controls::Border>()) { border.Background(brush); return true; }
    if (auto presenter = element.try_as<controls::ContentPresenter>()) { presenter.Background(brush); return true; }
    return false;
}

// The colour of a plain background as one number 0xAARRGGBB; transparent for any other brush or none.
double PackedBackground(const xaml::UIElement& element) {
    auto solid = BackgroundBrush(element).try_as<media::SolidColorBrush>();
    if (!solid) return 0;
    const winrt::Windows::UI::Color color = solid.Color();
    return static_cast<double>((static_cast<std::uint32_t>(color.A) << 24) | (static_cast<std::uint32_t>(color.R) << 16) |
                               (static_cast<std::uint32_t>(color.G) << 8) | static_cast<std::uint32_t>(color.B));
}

winrt::Windows::UI::Color ColorOfPacked(double packed) {
    const auto value = static_cast<std::uint32_t>(packed);
    return {static_cast<std::uint8_t>(value >> 24), static_cast<std::uint8_t>(value >> 16),
            static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value)};
}

bool HasBackground(const th::Animation& animation) {
    return std::any_of(animation.tracks.begin(), animation.tracks.end(),
                       [](const th::AnimationTrack& track) { return track.channel == Channel::Background; });
}

composition::AnimationDirection DirectionOf(th::Animation::Direction direction) {
    switch (direction) {
        case th::Animation::Direction::Reverse: return composition::AnimationDirection::Reverse;
        case th::Animation::Direction::Alternate: return composition::AnimationDirection::Alternate;
        case th::Animation::Direction::AlternateReverse: return composition::AnimationDirection::AlternateReverse;
        case th::Animation::Direction::Normal: break;
    }
    return composition::AnimationDirection::Normal;
}

// The keyframes of one track. A track without a point at 0 or at 1 starts or ends at the value the element had, as in
// CSS. `depth` is the Z of the element's Translation, which a box-shadow sets and a moving element keeps.
composition::KeyFrameAnimation Keyframes(const composition::Compositor& compositor, const th::AnimationTrack& track,
                                         const composition::CompositionEasingFunction& easing, float depth) {
    const bool fromOwn = track.points.front().offset > 0;
    const bool toOwn = track.points.back().offset < 1;
    if (track.channel == Channel::Opacity || track.channel == Channel::Rotation) {
        composition::ScalarKeyFrameAnimation scalar = compositor.CreateScalarKeyFrameAnimation();
        if (fromOwn) scalar.InsertExpressionKeyFrame(0.f, kStartingValue);
        for (const th::AnimationTrack::Point& point : track.points) {
            scalar.InsertKeyFrame(static_cast<float>(point.offset), static_cast<float>(point.x), easing);
        }
        if (toOwn) scalar.InsertExpressionKeyFrame(1.f, kStartingValue, easing);
        return scalar;
    }
    composition::Vector3KeyFrameAnimation vector = compositor.CreateVector3KeyFrameAnimation();
    const float z = track.channel == Channel::Scale ? 1.f : depth;
    if (fromOwn) vector.InsertExpressionKeyFrame(0.f, kStartingValue);
    for (const th::AnimationTrack::Point& point : track.points) {
        float3 value(static_cast<float>(point.x), static_cast<float>(point.y), z);
        vector.InsertKeyFrame(static_cast<float>(point.offset), value, easing);
    }
    if (toOwn) vector.InsertExpressionKeyFrame(1.f, kStartingValue, easing);
    return vector;
}

// One animation of the theme: a composition animation per track, all with its timing. Stopped, each gives the element
// the value it had before.
std::vector<composition::CompositionAnimation> Build(const composition::Compositor& compositor,
                                                     const th::Animation& animation, float depth) {
    const std::array<double, 4>& curve = animation.easing;
    composition::CubicBezierEasingFunction easing = compositor.CreateCubicBezierEasingFunction(
        float2(static_cast<float>(curve[0]), static_cast<float>(curve[1])),
        float2(static_cast<float>(curve[2]), static_cast<float>(curve[3])));
    std::vector<composition::CompositionAnimation> parts;
    for (const th::AnimationTrack& track : animation.tracks) {
        if (track.points.empty() || track.channel == Channel::Background) continue;
        composition::KeyFrameAnimation keyframes = Keyframes(compositor, track, easing, depth);
        keyframes.Duration(Span(animation.durationMs));
        keyframes.DelayTime(Span(animation.delayMs));
        keyframes.DelayBehavior(animation.fillBackwards ? composition::AnimationDelayBehavior::SetInitialValueBeforeDelay
                                                        : composition::AnimationDelayBehavior::SetInitialValueAfterDelay);
        keyframes.Direction(DirectionOf(animation.direction));
        keyframes.StopBehavior(composition::AnimationStopBehavior::SetToInitialValue);
        if (animation.iterations > 0 && animation.fillForwards) {
            keyframes.IterationBehavior(composition::AnimationIterationBehavior::Count);
            keyframes.IterationCount(animation.iterations);
        } else {
            keyframes.IterationBehavior(composition::AnimationIterationBehavior::Forever);
        }
        keyframes.Target(TargetOf(track.channel));
        parts.push_back(keyframes);
    }
    return parts;
}

th::ChannelValue OwnValue(const xaml::UIElement& element, Channel channel) {
    switch (channel) {
        case Channel::Scale: return {channel, element.Scale().x, element.Scale().y};
        case Channel::Rotation: return {channel, element.Rotation(), 0};
        case Channel::Translation: return {channel, element.Translation().x, element.Translation().y};
        case Channel::Background: return {channel, PackedBackground(element), 0};
        case Channel::Opacity: break;
    }
    return {channel, element.Opacity(), 0};
}

// The element's own value of a channel, from what StartLoops noted down.
th::ChannelValue OwnChannel(const std::vector<th::ChannelValue>& own, Channel channel) {
    for (const th::ChannelValue& value : own) {
        if (value.channel == channel) return value;
    }
    const double neutral = channel == Channel::Scale ? 1 : 0;
    return {channel, neutral, neutral};
}

void Apply(const xaml::UIElement& element, const std::vector<th::ChannelValue>& values) {
    for (const th::ChannelValue& value : values) {
        const float x = static_cast<float>(value.x);
        const float y = static_cast<float>(value.y);
        switch (value.channel) {
            case Channel::Scale: element.Scale(float3(x, y, 1.f)); break;
            case Channel::Rotation: element.Rotation(x); break;
            case Channel::Translation: element.Translation(float3(x, y, element.Translation().z)); break;
            case Channel::Background: SetBackgroundBrush(element, media::SolidColorBrush(ColorOfPacked(value.x))); break;
            case Channel::Opacity: element.Opacity(x); break;
        }
    }
}

// A stepped channel follows these values of a property set. Written on the element at each step, they made XAML walk its
// tree and draw the mask of the rounded corners again, for a move the compositor makes by itself.
// Each of the `beats` that move the channel comes on top, as in AddBeat.
std::wstring StepExpression(Channel channel, const std::vector<std::wstring>& beats) {
    std::wstring base;
    switch (channel) {
        case Channel::Scale: base = L"Vector3(step.ScaleX, step.ScaleY, 1)"; break;
        case Channel::Rotation: base = L"step.RotationX"; break;
        case Channel::Translation: base = L"Vector3(step.TranslationX, step.TranslationY, step.Depth)"; break;
        case Channel::Opacity: base = L"step.OpacityX"; break;
        case Channel::Background: return {};  // a brush, no property of the compositor's
    }
    const bool multiplies = channel == Channel::Scale || channel == Channel::Opacity;
    const bool vector = channel == Channel::Scale || channel == Channel::Translation;
    for (const std::wstring& beat : beats) base += (multiplies ? L" * step." : L" + step.") + beat + (vector ? L"" : L".X");
    return base;
}

// The property that holds what the `number`th beat of an element does to a channel.
std::wstring BeatName(int number, Channel channel) { return L"Beat" + std::to_wstring(number) + TargetOf(channel); }

// What a beat at `level` does to an element at rest, channel by channel.
std::vector<th::ChannelValue> BeatValues(const th::Animation& loop, double level) {
    std::vector<th::ChannelValue> values{{Channel::Scale, 1, 1}, {Channel::Opacity, 1, 1}};
    th::AddBeat(loop, level, {}, values);
    return values;
}

float3 BeatVector(const std::vector<th::ChannelValue>& values, Channel channel) {
    const auto value = std::find_if(values.begin(), values.end(),
                                    [&](const th::ChannelValue& known) { return known.channel == channel; });
    if (value == values.end()) return {};
    return {static_cast<float>(value->x), static_cast<float>(value->y), channel == Channel::Scale ? 1.f : 0.f};
}

void StepTo(const composition::CompositionPropertySet& step, const th::ChannelValue& value) {
    const std::wstring name = TargetOf(value.channel);
    step.InsertScalar(name + L"X", static_cast<float>(value.x));
    step.InsertScalar(name + L"Y", static_cast<float>(value.y));
}

bool Turns(const std::vector<th::Animation>& animations) {
    for (const th::Animation& animation : animations) {
        for (const th::AnimationTrack& track : animation.tracks) {
            if (track.channel == Channel::Scale || track.channel == Channel::Rotation) return true;
        }
    }
    return false;
}

}  // namespace

bool ThemeAnimations::Write(theme::NodeId id, const xaml::UIElement& element, const std::string& text,
                            winrt::Windows::Foundation::Point origin) {
    if (auto known = m_running.find(id); known != m_running.end()) {
        Stop(known->second);
        m_running.erase(known);
    }
    if (text.empty()) return true;
    std::optional<std::vector<th::Animation>> animations = th::DecodeAnimations(text);
    if (!animations) return false;

    Running running;
    running.element = HeldElement<xaml::UIElement>(element);
    running.text = text;
    if (!MotionAllowed()) {
        m_running.emplace(id, std::move(running));  // kept as written, so it is not tried again on every pass
        return true;
    }
    try {
        composition::Compositor compositor = xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
        if (Turns(*animations)) {
            Center(running, compositor, element, origin);
            if (!(origin.X == 0 && origin.Y == 0)) running.origin = origin;
        }
        std::vector<th::Animation> loops;
        for (const th::Animation& animation : *animations) {
            if (animation.iterations == 0 || HasBackground(animation)) {  // stepped: see StepLoops
                loops.push_back(animation);
                continue;
            }
            std::vector<composition::CompositionAnimation> parts = Build(compositor, animation, element.Translation().z);
            for (const composition::CompositionAnimation& part : parts) {
                element.StartAnimation(part);
                running.animations.push_back(part);
            }
            if (animation.iterations > 0 && !animation.fillForwards) {
                EndAt(running, animation.delayMs + animation.durationMs * animation.iterations, std::move(parts));
            }
        }
        if (std::any_of(loops.begin(), loops.end(), HasBackground)) {
            running.ownBackground = BackgroundBrush(element);  // what comes back when the colours stop
            running.backgroundAnimated = true;
        }
        if (!loops.empty()) StartLoops(running, std::move(loops));
    } catch (...) {
        Stop(running);  // an element Apple Music drives through its composition visual refuses these properties
        return false;
    }
    m_running.emplace(id, std::move(running));
    return true;
}

ThemeAnimations::~ThemeAnimations() {
    m_alive.reset();
    m_loopTimer.Stop();
}

void ThemeAnimations::StartLoops(Running& running, std::vector<th::Animation> loops) {
    xaml::UIElement element = Target(running);
    if (!element) return;
    for (const th::Animation& loop : loops) {
        for (const th::AnimationTrack& track : loop.tracks) {
            bool known = std::any_of(running.own.begin(), running.own.end(),
                                     [&](const th::ChannelValue& value) { return value.channel == track.channel; });
            if (!known) running.own.push_back(OwnValue(element, track.channel));
        }
    }
    running.loops = std::move(loops);
    running.started = std::chrono::steady_clock::now();
    running.lastStep = running.started;
    running.heldMs = 0;
    running.stillShown = false;
    if (Turns(running.loops) && running.animations.empty()) {
        // Nothing else turns the element: the centre follows its size at each step, not the expression.
        if (running.center) {
            try {
                element.StopAnimation(running.center);
            } catch (...) {
                // The animation already ended, or its element left the tree.
            }
            running.center = nullptr;
        }
        running.stepCentre = true;
    }
    const bool colourBeat = std::any_of(running.loops.begin(), running.loops.end(), [](const th::Animation& loop) {
        return loop.onBeat && HasBackground(loop);
    });
    if (running.animations.empty() && !colourBeat) StepByCompositor(running, element);
    std::weak_ptr<bool> alive = m_alive;
    m_loopTimer.Run(Span(1000.0 / kLoopFps), [this, alive] {
        if (!alive.expired()) StepLoops();
    });
}

// Ties the stepped channels of the element to a property set. An element that refuses is stepped by its own properties.
void ThemeAnimations::StepByCompositor(Running& running, const xaml::UIElement& element) {
    try {
        composition::Compositor compositor = xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
        composition::CompositionPropertySet step = compositor.CreatePropertySet();
        step.InsertScalar(L"Depth", element.Translation().z);
        std::map<Channel, std::vector<std::wstring>> beats;
        int number = 0;
        for (const th::Animation& loop : running.loops) {
            if (!loop.onBeat) continue;
            const std::vector<th::ChannelValue> rest = BeatValues(loop, audio::BeatPulse(loop.durationMs, KeyOf(loop).swings).Level());
            for (const th::AnimationTrack& track : loop.tracks) {
                const std::wstring name = BeatName(number, track.channel);
                step.InsertVector3(name, BeatVector(rest, track.channel));
                beats[track.channel].push_back(name);
            }
            number++;
        }
        for (const th::ChannelValue& own : running.own) {
            const std::wstring expression = StepExpression(own.channel, beats[own.channel]);
            if (expression.empty()) continue;
            StepTo(step, own);
            composition::ExpressionAnimation follow = compositor.CreateExpressionAnimation(expression);
            follow.SetReferenceParameter(L"step", step);
            follow.Target(TargetOf(own.channel));
            element.StartAnimation(follow);
            running.animations.push_back(follow);
        }
        running.step = step;
    } catch (...) {
        try {
            for (const composition::CompositionAnimation& follow : running.animations) element.StopAnimation(follow);
        } catch (...) {
            // Refused by the same element: nothing runs on it.
        }
        running.animations.clear();
    }
}

// The loops of the same length that move the same way on the same beats share one.
ThemeAnimations::BeatKey ThemeAnimations::KeyOf(const th::Animation& loop) {
    return {loop.durationMs, loop.direction == th::Animation::Direction::Alternate, loop.songBeat};
}

bool ThemeAnimations::FollowBeat(bool shown, std::set<BeatKey>& moved) {
    std::set<BeatKey> wanted;
    for (const auto& [id, running] : m_running) {
        for (const th::Animation& loop : running.loops) {
            if (shown && loop.onBeat) wanted.insert(KeyOf(loop));
        }
    }
    audio::SharedAudio* block = wanted.empty() ? nullptr : SharedAudioBlock();
    if (!block) {
        m_beats.clear();
        return false;
    }
    std::erase_if(m_beats, [&](const auto& entry) { return !wanted.contains(entry.first); });
    const int64_t nowMs = SharedAudioNowMs();
    m_beatAtMs = nowMs;
    const audio::BeatHit live = audio::ReadSharedBeat(*block);
    const auto onSong = [](const BeatKey& key) { return key.song; };
    std::optional<BeatSource::SongHit> song;
    if (std::any_of(wanted.begin(), wanted.end(), onSong)) song = InterfaceBeat().Hit(live, nowMs);
    // The song's beats alone, once placed against the sound, need no analysis of it.
    if (!song || !song->settled || !std::all_of(wanted.begin(), wanted.end(), onSong)) audio::DemandShared(*block, nowMs);
    for (const BeatKey& key : wanted) {
        audio::BeatPath& beat = m_beats.try_emplace(key, key.lengthMs, key.swings).first->second;
        if (beat.Follow(key.song && song ? song->hit : live, nowMs)) moved.insert(key);
    }
    return true;
}

audio::BeatPulse ThemeAnimations::BeatOf(const th::Animation& loop) const {
    const BeatKey key = KeyOf(loop);
    const auto known = m_beats.find(key);
    return known == m_beats.end() ? audio::BeatPulse(key.lengthMs, key.swings) : known->second.At(m_beatAtMs);
}

void ThemeAnimations::PlayBeats(const Running& running, const xaml::UIElement& element,
                                const std::set<BeatKey>& moved) const {
    const auto root = element.XamlRoot();
    const float scale = root ? static_cast<float>(root.RasterizationScale()) : 1.f;
    const float2 size = element.ActualSize() * scale;
    const float2 reach(size.x * std::max(running.origin.X, 1 - running.origin.X),
                       size.y * std::max(running.origin.Y, 1 - running.origin.Y));
    int number = -1;
    for (const th::Animation& loop : running.loops) {
        if (!loop.onBeat) continue;
        number++;
        const auto beat = m_beats.find(KeyOf(loop));
        if (beat == m_beats.end() || !moved.contains(beat->first)) continue;
        const composition::Compositor compositor = running.step.Compositor();
        const composition::StepEasingFunction hold = compositor.CreateStepEasingFunction(1);
        hold.IsFinalStepSingleFrame(true);  // the value stays until the next key
        const std::vector<audio::BeatPath::Key> keys = beat->second.Keys();
        const double lengthMs = keys.back().atMs;
        std::vector<composition::Vector3KeyFrameAnimation> moves;
        for (size_t i = 0; i < loop.tracks.size(); i++) moves.push_back(compositor.CreateVector3KeyFrameAnimation());
        std::vector<th::ChannelValue> shown;
        for (const audio::BeatPath::Key& key : keys) {
            std::vector<th::ChannelValue> values = BeatValues(loop, key.level);
            // Each key has the compositor draw the element again: none for a move too small to see.
            if (&key != &keys.back() && !th::Shows(shown, values, reach.x, reach.y)) continue;
            for (size_t i = 0; i < moves.size(); i++) {
                moves[i].InsertKeyFrame(static_cast<float>(key.atMs / lengthMs), BeatVector(values, loop.tracks[i].channel), hold);
            }
            shown = std::move(values);
        }
        for (size_t i = 0; i < moves.size(); i++) {
            moves[i].Duration(Span(lengthMs));
            running.step.StartAnimation(BeatName(number, loop.tracks[i].channel), moves[i]);
        }
    }
}

void ThemeAnimations::FollowFrames(bool follow) {
    if (!follow) {
        m_frames.revoke();
        return;
    }
    if (m_frames) return;
    try {
        m_frames = xaml::Media::CompositionTarget::Rendering(winrt::auto_revoke, [this](auto&&, auto&&) noexcept {
            const auto since = std::chrono::steady_clock::now() - m_stepAt;
            if (since < std::chrono::duration<double, std::milli>(kDrawnBeatMs)) return;
            try {
                StepLoops();
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    } catch (...) {
        // No frame events: the timer steps the loops.
    }
}

void ThemeAnimations::StepLoops() {
    const bool shown = !m_shown || m_shown();
    const bool playing = CurrentNowPlaying().playing;
    const auto now = std::chrono::steady_clock::now();
    m_stepAt = now;
    std::set<BeatKey> moved;  // the beats a new hit moves
    const bool onBeat = FollowBeat(shown, moved);
    // Paused, an `on-beat` loop goes back to rest first.
    const auto waits = [&](const th::Animation& loop) {
        return !playing && (loop.whilePlaying || (loop.onBeat && BeatOf(loop).Rests()));
    };
    // Paused, the timer ticks every kHiddenCheckMs: the stretch since the last tick was still a pause.
    const bool resumed = playing && !m_wasPlaying;
    m_wasPlaying = playing;
    bool any = false;
    bool drawsBeat = false;  // a beat is drawn here, step by step
    bool moving = false;  // a loop moves: the `playing` and `on-beat` ones hold still while no song plays
    for (auto& [id, running] : m_running) {
        if (running.loops.empty()) continue;
        any = true;
        const auto holds = [](const th::Animation& loop) { return loop.whilePlaying; };
        if (std::any_of(running.loops.begin(), running.loops.end(), waits) ||
            (resumed && std::any_of(running.loops.begin(), running.loops.end(), holds))) {
            running.heldMs += std::chrono::duration<double, std::milli>(now - running.lastStep).count();
        }
        running.lastStep = now;
        // Waiting loops show their held frame once, so the element does not stand untransformed until the first play.
        const bool still = std::all_of(running.loops.begin(), running.loops.end(), waits);
        if (still && running.stillShown) continue;  // its values stay as they are
        if (!still) {
            moving = true;
            running.stillShown = false;
        }
        xaml::UIElement element = shown ? Target(running) : nullptr;
        if (!element) continue;
        const double elapsedMs = std::chrono::duration<double, std::milli>(now - running.started).count();
        std::vector<th::ChannelValue> values;
        bool backgroundEnded = false;  // a finite animation without `forwards` that ended: the element's brush returns
        for (size_t i = 0; i < running.loops.size();) {
            const th::Animation& loop = running.loops[i];
            if (loop.onBeat) {  // added below, over what the others give
                i++;
                continue;
            }
            const double ms = loop.whilePlaying ? elapsedMs - running.heldMs : elapsedMs;
            const bool over = loop.iterations > 0 && ms >= loop.delayMs + loop.durationMs * loop.iterations;
            if (over && !loop.fillForwards) {
                // As in CSS, the element has its own values again: the channels go back, the brush is put back below.
                for (const th::AnimationTrack& track : loop.tracks) {
                    if (track.channel == Channel::Background) backgroundEnded = true;
                    else values.push_back(OwnChannel(running.own, track.channel));
                }
            } else {
                for (const th::ChannelValue& value : th::SampleAnimation(loop, ms, running.own)) values.push_back(value);
            }
            if (over) running.loops.erase(running.loops.begin() + static_cast<std::ptrdiff_t>(i));
            else i++;
        }
        for (const th::Animation& loop : running.loops) {
            if (!loop.onBeat || running.step) continue;
            th::AddBeat(loop, BeatOf(loop).Level(), running.own, values);
            drawsBeat = true;
        }
        try {
            if (running.step && !moved.empty()) PlayBeats(running, element, moved);
            if (running.stepCentre) {
                const float2 size = element.ActualSize();
                const float3 centre(size.x * running.origin.X, size.y * running.origin.Y, 0.f);
                if (centre.x != running.steppedCentre.x || centre.y != running.steppedCentre.y) {
                    element.CenterPoint(centre);
                    running.steppedCentre = centre;
                }
            }
            Show(running, element, values);
        } catch (...) {
            // An element that refuses a value keeps what it has: the next step writes it again.
        }
        running.stillShown = still;
        if (backgroundEnded) {
            // Apart from Apply: an element that refuses another track must still get its brush back, and the engine its
            // background again, since the loop that ended is gone and nothing would come back to it.
            try {
                SetBackgroundBrush(element, running.ownBackground);
            } catch (...) {
                // An element that refuses the brush keeps whatever it shows.
            }
            running.backgroundAnimated = false;
            running.wantedBackground.reset();
        }
    }
    FollowFrames(drawsBeat && onBeat && moving && InterfacePresence().Seen());
    if (!any) {
        m_loopTimer.Stop();
        return;
    }
    const double steppedMs = onBeat ? kBeatPollMs : 1000.0 / kLoopFps;
    m_loopTimer.Interval(Span(shown && moving ? steppedMs : kHiddenCheckMs));
}

void ThemeAnimations::Show(const Running& running, const xaml::UIElement& element,
                           const std::vector<th::ChannelValue>& values) {
    if (!running.step) return Apply(element, values);
    std::vector<th::ChannelValue> brushes;
    for (const th::ChannelValue& value : values) {
        if (value.channel == Channel::Background) brushes.push_back(value);
        else StepTo(running.step, value);
        // A box-shadow may have changed the depth the element keeps while it moves.
        if (value.channel == Channel::Translation) running.step.InsertScalar(L"Depth", element.Translation().z);
    }
    Apply(element, brushes);
}

bool ThemeAnimations::OwnsBackground(theme::NodeId id) const {
    auto known = m_running.find(id);
    return known != m_running.end() && known->second.backgroundAnimated;
}

void ThemeAnimations::WantBackground(theme::NodeId id, const theme::Value& value) {
    if (auto known = m_running.find(id); known != m_running.end() && known->second.backgroundAnimated) {
        known->second.wantedBackground = value;
    }
}

std::optional<theme::Value> ThemeAnimations::WantedBackground(theme::NodeId id) const {
    auto known = m_running.find(id);
    if (known == m_running.end() || !known->second.backgroundAnimated) return std::nullopt;
    return known->second.wantedBackground;
}

std::string ThemeAnimations::Read(theme::NodeId id) const {
    auto known = m_running.find(id);
    return known == m_running.end() ? std::string() : known->second.text;
}

// An element of Ampify's is held strongly, so it never dies here: one out of the tree (a sidebar entry or a kit node
// rebuilt) is let go too, or its loops would step a detached copy for the rest of the session. A decor is not: Apple
// may take it out between passes and the pass puts it back, still turning; Forget lets it go.
void ThemeAnimations::Sweep(const std::function<bool(theme::NodeId)>& isDecor) {
    for (auto it = m_running.begin(); it != m_running.end();) {
        bool gone = !Target(it->second);
        if (!gone && it->second.element.OwnedByAmpify() && !isDecor(it->first)) {
            try {
                auto element = it->second.element.get().try_as<xaml::FrameworkElement>();
                gone = element && !element.IsLoaded() && !xaml::Media::VisualTreeHelper::GetParent(element);
            } catch (...) {
                // A property read on an element being torn down: kept, and looked at again at the next sweep.
            }
        }
        if (!gone) {
            ++it;
            continue;
        }
        if (it->second.element.OwnedByAmpify()) Stop(it->second);
        for (const auto& timer : it->second.ends) timer.Stop();
        it = m_running.erase(it);
    }
}

void ThemeAnimations::Forget(theme::NodeId id) {
    auto known = m_running.find(id);
    if (known == m_running.end()) return;
    Stop(known->second);
    m_running.erase(known);
}

xaml::UIElement ThemeAnimations::Target(const Running& running) {
    return running.element.get();
}

void ThemeAnimations::Stop(Running& running) {
    for (const auto& timer : running.ends) timer.Stop();
    xaml::UIElement element = Target(running);
    if (!element) return;
    auto attempt = [](auto&& action) {
        try {
            action();
        } catch (...) {
            // The element may be torn down already: nothing is left to put back.
        }
    };
    for (const composition::CompositionAnimation& animation : running.animations) {
        attempt([&] { element.StopAnimation(animation); });
    }
    if (!running.own.empty()) {
        std::vector<th::ChannelValue> own;
        for (const th::ChannelValue& value : running.own) {
            if (value.channel != Channel::Background) own.push_back(value);  // the brush itself comes back below
        }
        attempt([&] { Apply(element, own); });
    }
    if (running.backgroundAnimated) attempt([&] { SetBackgroundBrush(element, running.ownBackground); });
    if (running.center) attempt([&] { element.StopAnimation(running.center); });
    if (running.centered) attempt([&] { element.CenterPoint(running.centerBefore); });
}

// CSS scales and turns around the origin, which is the centre unless the theme chose another: an origin left at 0,0
// means it did not. The centre follows the element's size through an expression, or is taken once without it.
void ThemeAnimations::Center(Running& running, const composition::Compositor& compositor,
                             const xaml::UIElement& element, winrt::Windows::Foundation::Point origin) {
    if (origin.X == 0 && origin.Y == 0) origin = {0.5f, 0.5f};
    running.centerBefore = element.CenterPoint();
    running.centered = true;
    try {
        composition::ExpressionAnimation center = compositor.CreateExpressionAnimation(
            L"Vector3(this.Target.ActualSize.X * originX, this.Target.ActualSize.Y * originY, 0)");
        center.SetScalarParameter(L"originX", origin.X);
        center.SetScalarParameter(L"originY", origin.Y);
        center.Target(L"CenterPoint");
        element.StartAnimation(center);
        running.center = center;
    } catch (...) {
        float2 size = element.ActualSize();
        element.CenterPoint(float3(size.x * origin.X, size.y * origin.Y, 0));
    }
}

void ThemeAnimations::EndAt(Running& running, double ms, std::vector<composition::CompositionAnimation> parts) {
    auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
    if (!queue) return;
    auto timer = queue.CreateTimer();
    timer.Interval(Span(ms));
    timer.IsRepeating(false);
    OnUiTick(timer, [element = running.element, parts = std::move(parts)](auto const&, auto const&) noexcept {
        try {
            if (xaml::UIElement target = element.get()) {
                for (const composition::CompositionAnimation& part : parts) target.StopAnimation(part);
            }
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    timer.Start();
    running.ends.push_back(timer);
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
