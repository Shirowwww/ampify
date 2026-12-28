#pragma once

// The `animation` values of a theme on Apple Music's live tree: keyframe animations of the compositor, started on the
// properties each element animates by itself (Opacity, Scale, Rotation, Translation), so they stay smooth while the
// interface thread is busy. Built only with the Windows App SDK headers (AMPIFY_WITH_XAML). Every member must be
// called on the interface thread.

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/audio/beat_pulse.hpp"
#include "../../core/theme/animation.hpp"
#include "../../core/theme/element_table.hpp"
#include "../player/presence_watch.hpp"
#include "../xaml/xaml_chrome.hpp"

namespace ampify::win {

// An endless animation does not go to the compositor: it would redraw the whole window at every frame of the screen
// (about 570 ms of processor a second at 240 Hz, for a turning record). The backend steps it itself, kLoopFps times a
// second, and not at all while the window is hidden or minimized. A beat goes to the compositor, one hit at a time.
class ThemeAnimations {
public:
    // `isDecor`: whether the element of an id is a decor in place.
    ThemeAnimations(theme::ElementTables& tables, std::function<bool(theme::NodeId)> isDecor);
    ~ThemeAnimations();
    ThemeAnimations(const ThemeAnimations&) = delete;
    ThemeAnimations& operator=(const ThemeAnimations&) = delete;

    // Whether the main window is on screen: the endless animations pause while it is not.
    void WindowShown(std::function<bool()> shown) { m_shown = std::move(shown); }
    // Runs the animations of `text` (EncodeAnimations) on the element in place of the ones it ran, scaling and turning
    // it around `origin`, relative to its size. An empty text stops them. False when the element refuses: Apple Music
    // drives it through its composition visual or a RenderTransform.
    bool Write(theme::NodeId id, const winrt::Microsoft::UI::Xaml::UIElement& element, const std::string& text,
               winrt::Windows::Foundation::Point origin);
    // The text of the animations running on the element, empty for none. A finite animation that ended still counts:
    // it does not start again on the next pass.
    std::string Read(theme::NodeId id) const;
    // True while an animation of the element draws its background colour: the engine must not write the element's
    // `background` meanwhile, or the two would take turns. The element's own brush comes back when the animation stops
    // or ends without `forwards`.
    bool OwnsBackground(theme::NodeId id) const;
    // The `background` the theme asked for meanwhile. It reads back as the element's value, so that the engine does not
    // write it again at every pass; nothing when no colour animation draws this element's background.
    void WantBackground(theme::NodeId id, const theme::Value& value);
    std::optional<theme::Value> WantedBackground(theme::NodeId id) const;
    // Stops and forgets the animations of an element Ampify made (a ::before or ::after decor) that leaves the tree:
    // such an element is held strongly, so the sweep never sees it go.
    void Forget(theme::NodeId id);

private:
    struct Running {
        // Held strongly when Ampify made it (a decor): otherwise the stepped loops of the turning artwork never ran.
        HeldElement<winrt::Microsoft::UI::Xaml::UIElement> element;
        std::string text;
        std::vector<winrt::Microsoft::UI::Composition::CompositionAnimation> animations;
        // Keeps the centre of scale and rotation on the origin while the element changes size.
        winrt::Microsoft::UI::Composition::ExpressionAnimation center{nullptr};
        bool centered = false;  // CenterPoint was changed: centerBefore goes back once the animations stop
        winrt::Windows::Foundation::Numerics::float3 centerBefore{};
        // An element a stepped animation turns or scales has its centre set from its size at each step: the expression
        // above followed the size of its visual, and a record the theme made smaller turned around the point of its old size.
        winrt::Windows::Foundation::Point origin{0.5f, 0.5f};
        bool stepCentre = false;
        winrt::Windows::Foundation::Numerics::float3 steppedCentre{};  // the CenterPoint set at the last step
        // A finite animation without `forwards` runs on and is stopped when it ends: stopping gives the element its
        // own values back, which a completed composition animation does not. The timers hold no pointer to this
        // object, only the element and the animations to stop.
        std::vector<winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer> ends;
        // The endless animations, stepped by StepLoops from `started`, and the element's values before them.
        std::vector<theme::Animation> loops;
        std::vector<theme::ChannelValue> own;
        // What the stepped channels and the beats follow, none for an element stepped by its own properties.
        winrt::Microsoft::UI::Composition::CompositionPropertySet step{nullptr};
        std::chrono::steady_clock::time_point started;
        // The time the `playing` loops spent holding still since `started`, counted from the step before.
        double heldMs = 0;
        std::chrono::steady_clock::time_point lastStep;
        bool stillShown = false;  // the held frame of the `playing` loops was applied while nothing plays
        // A background colour is stepped like an endless animation. The brush the element had goes back at the end.
        winrt::Microsoft::UI::Xaml::Media::Brush ownBackground{nullptr};
        bool backgroundAnimated = false;
        std::optional<theme::Value> wantedBackground;
    };

    static winrt::Microsoft::UI::Xaml::UIElement Target(const Running& running);
    static bool Gone(theme::NodeId id, const Running& running, const std::function<bool(theme::NodeId)>& isDecor);
    static void Stop(Running& running);
    static void Center(Running& running, const winrt::Microsoft::UI::Composition::Compositor& compositor,
                       const winrt::Microsoft::UI::Xaml::UIElement& element, winrt::Windows::Foundation::Point origin);
    static void EndAt(Running& running, double ms,
                      std::vector<winrt::Microsoft::UI::Composition::CompositionAnimation> parts);

    void StartLoops(Running& running, std::vector<theme::Animation> loops);
    static void StepByCompositor(Running& running, const winrt::Microsoft::UI::Xaml::UIElement& element);
    static void Show(const Running& running, const winrt::Microsoft::UI::Xaml::UIElement& element,
                     const std::vector<theme::ChannelValue>& values);
    void StepLoops();
    // Steps the loops with the frames of the screen while `follow`: a timer's uneven ticks showed on a pulse. XAML then
    // goes through a whole frame at each one of the screen's: only for the beats the compositor cannot draw.
    void FollowFrames(bool follow);
    // Where the beat of this loop is: at rest when it does not follow one.
    audio::BeatPulse BeatOf(const theme::Animation& loop) const;

    bool m_wasPlaying = true;  // at the previous step of the loops
    struct BeatKey {
        double lengthMs = 0;
        bool swings = false;
        bool song = false;  // on the song's own beats, not on the bass heard
        auto operator<=>(const BeatKey&) const = default;
    };
    static BeatKey KeyOf(const theme::Animation& loop);
    // Reads the beats for the `on-beat` and `on-song-beat` loops; asks for the analysis only while one is on screen, and
    // says whether one is. `moved` gets those a new hit moves.
    bool FollowBeat(bool shown, std::set<BeatKey>& moved);
    // Starts the move of the beats in `moved` on an element that follows its property set.
    void PlayBeats(const Running& running, const winrt::Microsoft::UI::Xaml::UIElement& element,
                   const std::set<BeatKey>& moved) const;
    std::map<BeatKey, audio::BeatPath> m_beats;
    std::int64_t m_beatAtMs = 0;  // when they were read, on the clock of the shared sound
    theme::ElementTable<Running> m_running;
    std::function<bool()> m_shown;
    winrt::Microsoft::UI::Xaml::Media::CompositionTarget::Rendering_revoker m_frames;
    std::chrono::steady_clock::time_point m_stepAt{};
    SeenTimer m_loopTimer;  // the loops' steps, stopped while the main window is not seen
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
