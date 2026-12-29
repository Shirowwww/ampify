#include "ui_motion.hpp"

#if defined(AMPIFY_WITH_XAML)

#include "../system/win_common.hpp"
#include "../xaml/xaml_chrome.hpp"

#include <algorithm>
#include <memory>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>

namespace ampify::win::motion {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace comp = winrt::Microsoft::UI::Composition;
namespace animation = winrt::Microsoft::UI::Xaml::Media::Animation;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;
using winrt::Windows::Foundation::IInspectable;

namespace {

// Quick out, soft landing: the curve of every move on Ampify's surfaces.
comp::CubicBezierEasingFunction Easing(const comp::Compositor& compositor) {
    return compositor.CreateCubicBezierEasingFunction(float2{0.2f, 0.8f}, float2{0.2f, 1.0f});
}

}  // namespace

void Enter(const xaml::UIElement& element, float rise, std::chrono::milliseconds duration) noexcept {
    try {
        if (!element) return;
        comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(element);
        xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(element, true);
        if (!MotionAllowed()) {
            visual.Opacity(1);
            visual.Properties().InsertVector3(L"Translation", float3{0, 0, 0});
            return;
        }
        comp::Compositor compositor = visual.Compositor();
        comp::CubicBezierEasingFunction ease = Easing(compositor);
        comp::ScalarKeyFrameAnimation fade = compositor.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0, 0);
        fade.InsertKeyFrame(1, 1, ease);
        fade.Duration(duration);
        comp::Vector3KeyFrameAnimation lift = compositor.CreateVector3KeyFrameAnimation();
        lift.InsertKeyFrame(0, float3{0, rise, 0});
        lift.InsertKeyFrame(1, float3{0, 0, 0}, ease);
        lift.Duration(duration);
        visual.StartAnimation(L"Opacity", fade);
        visual.StartAnimation(L"Translation", lift);
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

void Slide(const xaml::UIElement& element, float dx, float dy, std::chrono::milliseconds duration) noexcept {
    try {
        if (!element || !MotionAllowed()) return;
        comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(element);
        xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(element, true);
        comp::Compositor compositor = visual.Compositor();
        comp::Vector3KeyFrameAnimation slide = compositor.CreateVector3KeyFrameAnimation();
        slide.SetVector3Parameter(L"from", float3{dx, dy, 0});
        slide.InsertExpressionKeyFrame(0, L"this.StartingValue + from");
        slide.InsertKeyFrame(1, float3{0, 0, 0}, Easing(compositor));
        slide.Duration(duration);
        visual.StartAnimation(L"Translation", slide);
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

namespace {

constexpr std::chrono::milliseconds kLoaded{220};  // a picture showing once it is loaded
constexpr std::chrono::milliseconds kGive{160};    // the scale of what is under the pointer
constexpr std::chrono::milliseconds kColour{320};  // a surface that takes another colour, with the song's for instance
constexpr float kSmallMark = 0.7f;                 // the size a mark that changed grows from

std::chrono::milliseconds Milliseconds(double ms) {
    return std::chrono::milliseconds(static_cast<int64_t>(ms));
}

// From `from` to `to` on one of the element's properties. It shows `from` while it waits.
template <typename Animation, typename Value>
void Run(const xaml::UIElement& element, const Animation& run, const wchar_t* property, Value from, Value to,
         std::chrono::milliseconds duration, std::chrono::milliseconds delay) {
    run.InsertKeyFrame(0, from);
    run.InsertKeyFrame(1, to, Easing(run.Compositor()));
    run.Duration(std::max(duration, std::chrono::milliseconds(1)));  // Windows refuses a duration of 0
    run.DelayTime(delay);
    run.DelayBehavior(comp::AnimationDelayBehavior::SetInitialValueBeforeDelay);
    run.Target(property);
    element.StartAnimation(run);
}

void FadeIn(const xaml::UIElement& element, std::chrono::milliseconds duration, std::chrono::milliseconds delay) {
    const comp::Compositor compositor = xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
    Run(element, compositor.CreateScalarKeyFrameAnimation(), L"Opacity", 0.0f, static_cast<float>(element.Opacity()), duration, delay);
}

}  // namespace

void Arrive(const xaml::FrameworkElement& element, const uirender::Entrance& entrance) noexcept {
    using Move = uirender::Entrance::Move;
    try {
        if (!element || entrance.move == Move::None || !MotionAllowed()) return;
        const auto duration = Milliseconds(entrance.ms);
        const auto delay = Milliseconds(entrance.delayMs);
        const comp::Compositor compositor = xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
        if (entrance.move == Move::GrowUp || entrance.move == Move::GrowRight) {
            const bool up = entrance.move == Move::GrowUp;
            const float3 full = element.Scale();
            // From its edge; one with a scale of its own keeps the centre that scale is around.
            if (full == float3{1, 1, 1}) element.CenterPoint({0, up ? static_cast<float>(element.ActualHeight()) : 0, 0});
            Run(element, compositor.CreateVector3KeyFrameAnimation(), L"Scale", up ? float3{full.x, 0, 1} : float3{0, full.y, 1},
                full, duration, delay);
            return;
        }
        FadeIn(element, duration, delay);
        if (entrance.move != Move::Rise) return;
        Run(element, compositor.CreateVector3KeyFrameAnimation(), L"Translation", float3{0, kRise, 0}, float3{0, 0, 0}, duration, delay);
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

void ShowLoaded(const xaml::UIElement& element) noexcept {
    try {
        if (element && MotionAllowed()) FadeIn(element, kLoaded, std::chrono::milliseconds(0));
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

void Pop(const xaml::FrameworkElement& element) noexcept {
    try {
        if (!element || !MotionAllowed()) return;
        // Its centre is known once it has a size: at once in place, else when it is loaded.
        const auto grow = [](const xaml::FrameworkElement& shown) {
            const comp::Compositor compositor = xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
            shown.CenterPoint({static_cast<float>(shown.ActualWidth() / 2), static_cast<float>(shown.ActualHeight() / 2), 0});
            FadeIn(shown, kGive, std::chrono::milliseconds(0));
            Run(shown, compositor.CreateVector3KeyFrameAnimation(), L"Scale", float3{kSmallMark, kSmallMark, 1},
                float3{1, 1, 1}, kLoaded, std::chrono::milliseconds(0));
        };
        if (element.IsLoaded() && element.ActualWidth() > 0) return grow(element);
        auto token = std::make_shared<winrt::event_token>();
        *token = element.Loaded([grow, token](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
            try {
                auto loaded = sender.as<xaml::FrameworkElement>();
                loaded.Loaded(*token);  // once
                grow(loaded);
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

void EaseBackground(const xaml::FrameworkElement& element) noexcept {
    try {
        if (!element || !MotionAllowed()) return;
        const auto ease = [](const auto& host) {
            if (host.BackgroundTransition()) return;
            xaml::BrushTransition fade;
            fade.Duration(kColour);
            host.BackgroundTransition(fade);
        };
        if (auto border = element.try_as<xaml::Controls::Border>()) ease(border);
        else if (auto panel = element.try_as<xaml::Controls::Panel>()) ease(panel);
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

void GiveUnderPointer(const xaml::FrameworkElement& element, float hover, float pressed, std::function<bool()> answers) {
    const auto to = [answers = std::move(answers)](float scale) {
        return [answers, scale](IInspectable const& sender, xaml::Input::PointerRoutedEventArgs const&) noexcept {
            try {
                auto given = sender.as<xaml::FrameworkElement>();
                if ((!answers() && scale != 1) || !MotionAllowed()) return;
                if (!given.ScaleTransition()) {
                    if (scale == 1) return;  // never scaled
                    xaml::Vector3Transition ease;
                    ease.Duration(kGive);
                    given.ScaleTransition(ease);
                }
                given.CenterPoint({static_cast<float>(given.ActualWidth() / 2), static_cast<float>(given.ActualHeight() / 2), 0});
                given.Scale({scale, scale, 1});
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        };
    };
    element.PointerEntered(to(hover));
    element.PointerPressed(to(pressed));
    element.PointerReleased(to(hover));
    element.PointerExited(to(1));
    element.PointerCanceled(to(1));
    element.PointerCaptureLost(to(1));
}

void FadeTo(const xaml::UIElement& element, double opacity, std::chrono::milliseconds duration) noexcept {
    try {
        if (!element) return;
        if (!MotionAllowed()) {
            element.OpacityTransition(nullptr);
        } else if (!element.OpacityTransition()) {
            xaml::ScalarTransition fade;
            fade.Duration(duration);
            element.OpacityTransition(fade);
        }
        element.Opacity(opacity);
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
}

namespace {

using winrt::Windows::Foundation::TimeSpan;

// WinUI's page navigation keyframes (dxaml/phone/lib/ThemeTransitions.cpp): the old page goes in 150 ms on the spline
// (0.7, 0) (1, 0.5), the new one shows at 150 ms and lands at 450 ms on the spline (0.1, 0.9) (0.2, 1).
constexpr TimeSpan kOut = std::chrono::milliseconds{150};
constexpr TimeSpan kIn = std::chrono::milliseconds{450};
constexpr double kLeft = 150;   // how far a subpage slides on the left side, going or coming back
constexpr double kRight = 200;  // and on the right side
constexpr double kBelow = 140;  // and a page below its place

animation::KeySpline Spline(float x1, float y1, float x2, float y2) {
    animation::KeySpline spline;
    spline.ControlPoint1(winrt::Windows::Foundation::Point{x1, y1});
    spline.ControlPoint2(winrt::Windows::Foundation::Point{x2, y2});
    return spline;
}

animation::KeySpline OutSpline() { return Spline(0.7f, 0.0f, 1.0f, 0.5f); }
animation::KeySpline InSpline() { return Spline(0.1f, 0.9f, 0.2f, 1.0f); }

void Hold(const animation::DoubleAnimationUsingKeyFrames& run, double value, TimeSpan at) {
    animation::DiscreteDoubleKeyFrame key;
    key.KeyTime(animation::KeyTimeHelper::FromTimeSpan(at));
    key.Value(value);
    run.KeyFrames().Append(key);
}

void Ease(const animation::DoubleAnimationUsingKeyFrames& run, double value, TimeSpan at,
          const animation::KeySpline& spline) {
    animation::SplineDoubleKeyFrame key;
    key.KeyTime(animation::KeyTimeHelper::FromTimeSpan(at));
    key.Value(value);
    key.KeySpline(spline);
    run.KeyFrames().Append(key);
}

void Add(const animation::Storyboard& story, const animation::DoubleAnimationUsingKeyFrames& run,
         const xaml::DependencyObject& target, const wchar_t* property) {
    animation::Storyboard::SetTarget(run, target);
    animation::Storyboard::SetTargetProperty(run, property);
    story.Children().Append(run);
}

bool IsIdentity(const xaml::Media::Transform& transform) {
    auto matrix = transform.try_as<xaml::Media::MatrixTransform>();
    if (!matrix) return false;
    xaml::Media::Matrix m = matrix.Matrix();
    return m.M11 == 1 && m.M12 == 0 && m.M21 == 0 && m.M22 == 1 && m.OffsetX == 0 && m.OffsetY == 0;
}

// A TranslateTransform put on `element` for the move, or null when it has a transform of its own that does something,
// which stays. WinUI reports an identity MatrixTransform for an element given none: that one is put back afterwards
// (Settle), or the property cleared again when it was never set.
xaml::Media::TranslateTransform Shift(PageSwap& swap, const xaml::UIElement& element) {
    if (!element) return nullptr;
    xaml::Media::Transform current = element.RenderTransform();
    if (current && !IsIdentity(current)) return nullptr;
    const bool unset = element.ReadLocalValue(xaml::UIElement::RenderTransformProperty()) ==
                       xaml::DependencyProperty::UnsetValue();
    xaml::Media::TranslateTransform shift;
    element.RenderTransform(shift);
    swap.shifts.push_back({element, shift, unset ? nullptr : current});
    return shift;
}

// Opacity `value` from `at` on, for a part that only changes places.
void Show(const animation::Storyboard& story, const xaml::UIElement& element, double value, TimeSpan at) {
    animation::DoubleAnimationUsingKeyFrames show;
    if (value > 0) Hold(show, 0, TimeSpan{0});
    Hold(show, value, at);
    Add(story, show, element, L"Opacity");
}

void Leave(PageSwap& swap, const animation::Storyboard& story, const PageSwapParts& parts, Navigation how, Heading way) {
    const bool slide = how == Navigation::Subpage;
    const bool forward = way == Heading::Forward;
    if (parts.leaving) {
        animation::DoubleAnimationUsingKeyFrames away;
        if (!slide && forward) {
            Ease(away, 0, kOut, OutSpline());
            Add(story, away, parts.leaving, L"Opacity");
        } else if (auto shift = Shift(swap, parts.leaving)) {
            Ease(away, !slide ? kBelow : forward ? -kLeft : kRight, kOut, OutSpline());
            Add(story, away, shift, slide ? L"X" : L"Y");
        }
    }
    if (parts.hidden) Show(story, parts.hidden, 0, kOut);
}

void Come(PageSwap& swap, const animation::Storyboard& story, const PageSwapParts& parts, Navigation how, Heading way) {
    if (!parts.coming) return;
    const bool slide = how == Navigation::Subpage;
    const bool forward = way == Heading::Forward;
    const double opacity = parts.coming.Opacity();
    if (!slide && !forward) {
        animation::DoubleAnimationUsingKeyFrames fade;
        Hold(fade, 0, TimeSpan{0});
        Hold(fade, 0, kOut);
        Ease(fade, opacity, kIn, InSpline());
        Add(story, fade, parts.coming, L"Opacity");
        return;
    }
    Show(story, parts.coming, opacity, kOut);
    if (auto shift = Shift(swap, parts.coming)) {
        const double from = !slide ? kBelow : forward ? kRight : -kLeft;
        animation::DoubleAnimationUsingKeyFrames in;
        Hold(in, from, TimeSpan{0});
        Hold(in, from, kOut);
        Ease(in, 0, kIn, InSpline());
        Add(story, in, shift, slide ? L"X" : L"Y");
    }
}

}  // namespace

PageSwap SwapPages(const PageSwapParts& parts, Navigation how, Heading way, std::function<void()> done) noexcept {
    auto finish = [](const std::function<void()>& callback) noexcept {
        try {
            if (callback) callback();
        } catch (...) {
            // Runs inside Apple Music's XAML frame: nothing may escape.
        }
    };
    PageSwap swap;
    try {
        if (!MotionAllowed()) {
            finish(done);
            return swap;
        }
        animation::Storyboard story;
        Leave(swap, story, parts, how, way);
        Come(swap, story, parts, how, way);
        const TimeSpan headers = parts.headersAtOnce ? TimeSpan{0} : kOut;
        if (parts.headerLeaving) Show(story, parts.headerLeaving, 0, headers);
        if (parts.headerComing && !parts.headersAtOnce) {
            Show(story, parts.headerComing, parts.headerComing.Opacity(), headers);
        }
        story.Completed([finish, done](IInspectable const&, IInspectable const&) noexcept { finish(done); });
        story.Begin();
        swap.story = story;
    } catch (...) {
        Settle(swap);
        finish(done);
    }
    return swap;
}

void Settle(PageSwap& swap) noexcept {
    try {
        if (swap.story) swap.story.Stop();  // the animated values go, the elements' own come back
        for (const PageShift& moved : swap.shifts) {
            if (moved.element.RenderTransform() != moved.shift) continue;  // changed since: left as it is
            if (moved.before) {
                moved.element.RenderTransform(moved.before);
            } else {
                moved.element.ClearValue(xaml::UIElement::RenderTransformProperty());
            }
        }
    } catch (...) {
        // Called from handlers inside Apple Music's XAML frame: nothing may escape.
    }
    swap = {};
}

}  // namespace ampify::win::motion

#endif  // AMPIFY_WITH_XAML
