#if defined(AMPIFY_WITH_XAML)

#include "playing_bars.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "../../core/player/now_playing.hpp"
#include "../xaml/xaml_chrome.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace media = xaml::Media;
namespace comp = winrt::Microsoft::UI::Composition;

// Apple's loop, in Apple Music 1.1795: the height of each bar, one keyframe every 250 ms.
constexpr wchar_t kBarSize[] = L"Size";
constexpr wchar_t kPlace[] = L"Progress";
constexpr auto kLoop = std::chrono::milliseconds(2750);
constexpr int kStepsPerLoop = 165;  // 60 a second
// The bars rise and fall in 400 ms before and after their loop: what still runs after this is the loop.
constexpr auto kOnlyALoop = std::chrono::milliseconds(700);
constexpr auto kOldWalk = std::chrono::seconds(15);  // a theme walks the tree more often
constexpr auto kNextWalk = std::chrono::milliseconds(2500);  // without one, while the bars of a new song are missing
constexpr std::size_t kSearchLimit = 12000;
constexpr wchar_t kControlName[] = L"BouncyBarAnimation";
constexpr int kDepth = 2;  // BouncyBarControl > Grid#barsGrid > Canvas#bar0Host

struct Bar {
    comp::CompositionGeometry shape{nullptr};
    comp::AnimationController loop{nullptr};  // the one seen last on the shape
    std::chrono::steady_clock::time_point since;
    bool slowed = false;
    bool still = false;  // slowed, and held in place while nobody sees it
};

// Interface thread only. Never freed: releasing WinRT objects while the process exits can crash it.
std::vector<Bar>& Bars() {
    static auto* bars = new std::vector<Bar>();
    return *bars;
}

void AddShapes(const xaml::DependencyObject& element, int depth, std::vector<comp::CompositionGeometry>& found) {
    if (auto ui = element.try_as<xaml::UIElement>()) {
        if (auto drawn = xaml::Hosting::ElementCompositionPreview::GetElementChildVisual(ui).try_as<comp::ShapeVisual>()) {
            for (const comp::CompositionShape& shape : drawn.Shapes()) {
                auto sprite = shape.try_as<comp::CompositionSpriteShape>();
                auto bar = sprite ? sprite.Geometry().try_as<comp::CompositionRoundedRectangleGeometry>() : nullptr;
                if (bar && bar.TryGetAnimationController(kBarSize)) found.push_back(bar);
            }
        }
    }
    if (depth == 0) return;
    const int count = media::VisualTreeHelper::GetChildrenCount(element);
    for (int i = 0; i < count; i++) AddShapes(media::VisualTreeHelper::GetChild(element, i), depth - 1, found);
}

// Every such control of the window, the rows not playing included: the next song's is one of them.
std::vector<xaml::FrameworkElement>& Controls() {
    static auto* controls = new std::vector<xaml::FrameworkElement>();
    return *controls;
}

std::chrono::steady_clock::time_point& LastWalk() {
    static std::chrono::steady_clock::time_point last;
    return last;
}

// With no theme on, nothing walks the tree.
void FindControls() {
    xaml::Window window = AppWindowOf(WindowRole::Main);
    if (!window || !window.Content()) return;
    std::vector<xaml::FrameworkElement>& controls = Controls();
    controls.clear();
    std::vector<xaml::DependencyObject> queue{window.Content()};
    for (std::size_t i = 0; i < queue.size() && queue.size() < kSearchLimit; i++) {
        auto control = queue[i].try_as<xaml::Controls::Control>();
        if (control && control.Name() == kControlName) {
            controls.push_back(control);
            continue;
        }
        const int count = media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(media::VisualTreeHelper::GetChild(queue[i], child));
    }
}

// The same loop, its position stepped by the compositor itself: nothing to do here until Apple starts another.
void Slow(const comp::AnimationController& loop) {
    const comp::Compositor compositor = loop.Compositor();
    auto position = compositor.CreateScalarKeyFrameAnimation();
    position.InsertKeyFrame(0, 0);
    position.InsertKeyFrame(1, 1, compositor.CreateStepEasingFunction(kStepsPerLoop));
    position.Duration(kLoop);
    position.IterationBehavior(comp::AnimationIterationBehavior::Forever);
    loop.Pause();
    loop.StartAnimation(kPlace, position);
}

void KeepNew(const std::vector<comp::CompositionGeometry>& shapes) {
    std::vector<Bar>& bars = Bars();
    for (const comp::CompositionGeometry& shape : shapes) {
        const bool known = std::any_of(bars.begin(), bars.end(), [&](const Bar& bar) { return bar.shape == shape; });
        if (!known) bars.push_back({shape});
    }
}

void FindBars() {
    std::vector<comp::CompositionGeometry> shapes;
    for (const xaml::FrameworkElement& control : Controls()) AddShapes(control, kDepth, shapes);
    std::erase_if(Bars(), [&](const Bar& bar) {
        return std::find(shapes.begin(), shapes.end(), bar.shape) == shapes.end();
    });
    KeepNew(shapes);
}

}  // namespace

void SetPlayingBars(std::vector<xaml::FrameworkElement> controls) {
    Controls() = std::move(controls);
    LastWalk() = std::chrono::steady_clock::now();
    FindBars();
}

void AddPlayingBars(const std::vector<xaml::FrameworkElement>& controls) {
    std::vector<xaml::FrameworkElement>& all = Controls();
    std::vector<comp::CompositionGeometry> shapes;
    for (const xaml::FrameworkElement& control : controls) {
        if (std::find(all.begin(), all.end(), control) == all.end()) all.push_back(control);
        AddShapes(control, kDepth, shapes);
    }
    KeepNew(shapes);
}

namespace {

void SlowBars(bool seen) noexcept {
    try {
        const auto now = std::chrono::steady_clock::now();
        const bool playing = CurrentNowPlaying().playing;
        // The theme's walk of the tree may come 12 s after a song change: until all is slowed, the bars are looked for here.
        const bool settled = !Bars().empty() && std::all_of(Bars().begin(), Bars().end(), [](const Bar& bar) {
            return bar.slowed && bar.shape.TryGetAnimationController(kBarSize) == bar.loop;
        });
        // Settled, the bars of another page or pane may still show later: a slower walk finds them.
        static std::chrono::steady_clock::time_point ownWalk;
        const bool walks = seen && now - LastWalk() > kOldWalk && now - ownWalk > (settled ? kOldWalk : kNextWalk);
        if (playing && walks) {
            ownWalk = now;
            FindControls();
        }
        if (playing && (walks || !settled)) FindBars();
        for (Bar& bar : Bars()) {
            comp::AnimationController loop = bar.shape.TryGetAnimationController(kBarSize);
            if (loop != bar.loop) {
                bar.loop = loop;
                bar.since = now;
                bar.slowed = false;
                bar.still = false;
            }
            if (!loop) continue;
            if (!bar.slowed && playing && now - bar.since >= kOnlyALoop) {
                bar.slowed = true;  // refused once is refused for good: Apple's own pace stays
                Slow(loop);
            }
            if (!bar.slowed || bar.still != seen) continue;
            bar.still = !seen;
            if (seen) Slow(loop);
            else loop.StopAnimation(kPlace);
        }
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

}  // namespace

void KeepPlayingBars(Journal&) noexcept { SlowBars(true); }

void HoldPlayingBars() noexcept { SlowBars(false); }

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
