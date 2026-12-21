#include "ui_motion.hpp"

#if defined(AMPIFY_WITH_XAML)

#include "../system/win_common.hpp"
#include "../xaml/xaml_chrome.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Microsoft.UI.Composition.h>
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
