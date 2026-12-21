#include "scroll_stop.hpp"

#if defined(AMPIFY_WITH_XAML)

#include "../system/win_common.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "../xaml/xaml_chrome.hpp"

#include "../../core/base/journal.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int kMaxDepth = 64;  // a press deep in a page reaches its scrollers well before this

struct State {
    winrt::weak_ref<xaml::UIElement> content;
    winrt::Windows::Foundation::IInspectable handler{nullptr};  // boxed, as AddHandler takes it
    bool noted = false;
};

State& TheState() {
    static State* state = new State();  // never destroyed, like the other services of the interface thread
    return *state;
}

// Each scroller around the pressed element stops where it is now: the wheel's easing runs as a direct manipulation,
// which ChangeView alone does not interrupt (seen on 1.1792); a scroller at rest does not move.
void StopScrollersAround(xaml::DependencyObject element) {
    for (int depth = 0; element && depth < kMaxDepth; ++depth) {
        if (auto scroller = element.try_as<controls::ScrollViewer>()) {
            scroller.CancelDirectManipulations();
            using Offset = winrt::Windows::Foundation::IReference<double>;
            scroller.ChangeView(Offset(scroller.HorizontalOffset()), Offset(scroller.VerticalOffset()), nullptr, true);
        }
        element = xaml::Media::VisualTreeHelper::GetParent(element);
    }
}

void OnPressed(const winrt::Windows::Foundation::IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
    try {
        if (args.Pointer().PointerDeviceType() != winrt::Microsoft::UI::Input::PointerDeviceType::Mouse) return;
        StopScrollersAround(args.OriginalSource().try_as<xaml::DependencyObject>());
    } catch (const winrt::hresult_error&) {
        // A scroller closed under the press: nothing to stop.
    }
}

}  // namespace

void KeepScrollStop(Journal& journal) noexcept {
    try {
        State& state = TheState();
        xaml::Window window = AppWindowOf(WindowRole::Main);
        xaml::UIElement content = window ? window.Content() : nullptr;
        if (!content || state.content.get() == content) return;
        if (!state.handler) state.handler = winrt::box_value(xaml::Input::PointerEventHandler(&OnPressed));
        if (auto old = state.content.get()) old.RemoveHandler(xaml::UIElement::PointerPressedEvent(), state.handler);
        content.AddHandler(xaml::UIElement::PointerPressedEvent(), state.handler, true);
        state.content = winrt::make_weak(content);
        if (!state.noted) journal.Write("Scrolling: a press stops a page still gliding from the wheel");
        state.noted = true;
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
