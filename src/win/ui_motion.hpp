#pragma once

// The motion of what Ampify draws itself (its settings page, its cards): one set of durations and one easing, so
// everything that moves on those surfaces moves alike. Each helper gives the final state at once when Windows'
// animation effects are off (MotionAllowed). Themes animate Apple's elements through their own `transition`.

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <functional>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

namespace ampify::win::motion {

inline constexpr std::chrono::milliseconds kQuick{120};   // a state that follows the pointer or a click
inline constexpr std::chrono::milliseconds kSwitch{180};  // content that replaces other content
inline constexpr float kRise = 8;                         // how far content comes from when it appears

// Fades `element` in while it rises `rise` pixels into place, on the compositor: no layout pass, nothing under it
// moves. For content that just became visible (a tab's page, the results of a search).
void Enter(const winrt::Microsoft::UI::Xaml::UIElement& element, float rise = kRise,
           std::chrono::milliseconds duration = kSwitch) noexcept;

// Eases the opacity of `element` to `opacity` (selected and unselected states, a ring that shows the choice).
void FadeTo(const winrt::Microsoft::UI::Xaml::UIElement& element, double opacity,
            std::chrono::milliseconds duration = kQuick) noexcept;

// A WinUI page navigation (SlideNavigationTransitionInfo from the right, EntranceNavigationTransitionInfo), for a page
// that no Frame of Ampify's holds: Apple Music's page under an Ampify page, which WinUI's transitions cannot reach. One
// Storyboard drives all of it with WinUI's keyframes, so its parts keep in step however late the first frame is drawn.
// In the first 150 ms `leaving` goes, at 150 ms `hidden` goes out, then `coming` arrives until 450 ms:
//   Subpage, forward: 150 px away to the left, then in from 200 px to the right; back: out 200 px to the right, then in
//   from 150 px to the left.
//   Page, forward: fades, then rises from 140 px below; back: sinks 140 px, then fades in where it is.
// The headers change places at the start when both are trails (WinUI's stays while the pages under it slide), else at
// 150 ms. Element properties, as WinUI's transitions animate, never a hand-out visual, which would make Apple's own
// Translation, Scale and Rotation throw. `done` runs at the end, or at once when animations are off; Settle stops it and
// takes back the transforms it put on.
enum class Navigation { Subpage, Page };
enum class Heading { Forward, Back };
struct PageSwapParts {
    winrt::Microsoft::UI::Xaml::UIElement leaving{nullptr};
    winrt::Microsoft::UI::Xaml::UIElement hidden{nullptr};
    winrt::Microsoft::UI::Xaml::UIElement coming{nullptr};
    winrt::Microsoft::UI::Xaml::UIElement headerLeaving{nullptr};
    winrt::Microsoft::UI::Xaml::UIElement headerComing{nullptr};
    bool headersAtOnce = false;
};
struct PageShift {
    winrt::Microsoft::UI::Xaml::UIElement element{nullptr};
    winrt::Microsoft::UI::Xaml::Media::TranslateTransform shift{nullptr};  // put on the element for the move
    winrt::Microsoft::UI::Xaml::Media::Transform before{nullptr};          // its own (identity) one, null when unset
};
struct PageSwap {
    winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard story{nullptr};
    std::vector<PageShift> shifts;
};
PageSwap SwapPages(const PageSwapParts& parts, Navigation how, Heading way, std::function<void()> done) noexcept;
void Settle(PageSwap& swap) noexcept;

}  // namespace ampify::win::motion

#endif  // AMPIFY_WITH_XAML
