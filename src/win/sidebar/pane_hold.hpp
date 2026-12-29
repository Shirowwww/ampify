#pragma once
// WinUI folds a pane open over the page once an entry of it is selected, and Apple Music selects its page's entry as the
// pane opens. Under an Ampify page, where Ampify puts that entry out, the sidebar closed as it opened. PaneHold refuses
// that one close. Interface thread only.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace ampify::win {

// What Apple's header shows in an open pane: its PaneClosing handler hides the title and "···", and only its
// PaneOpening shows them again. A refused close puts them back with ShowAgain. Only shown, never hidden: Ampify's pin
// shows after the opening, and hiding it under the keyboard sent the focus to the search.
std::vector<winrt::Microsoft::UI::Xaml::UIElement> ShownInPaneHeader(
    const winrt::Microsoft::UI::Xaml::Controls::NavigationView& navigation);
void ShowAgain(const std::vector<winrt::Microsoft::UI::Xaml::UIElement>& elements);

class PaneHold : public std::enable_shared_from_this<PaneHold> {
public:
    static std::shared_ptr<PaneHold> On(const winrt::Microsoft::UI::Xaml::Controls::NavigationView& navigation);

    // An entry was selected: the pane stays open for the moment WinUI takes to fold it, once each time it opens. Then
    // runs `after`, at once for a pane that is folded or beside the page.
    void EntrySelected(std::function<void()> after);
    void Release() noexcept;

private:
    explicit PaneHold(const winrt::Microsoft::UI::Xaml::Controls::NavigationView& navigation) : m_navigation(navigation) {}
    void Listen();
    void Reopen();

    winrt::Microsoft::UI::Xaml::Controls::NavigationView m_navigation{nullptr};
    winrt::event_token m_opening{};
    winrt::event_token m_closing{};
    std::int64_t m_open = 0;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{nullptr};
    std::vector<winrt::Microsoft::UI::Xaml::UIElement> m_header;
    bool m_held = false;
    bool m_spent = false;  // held once since the pane opened: a second time would open and close it without end
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
