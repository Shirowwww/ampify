#include "pane_hold.hpp"

#if defined(AMPIFY_WITH_XAML)

#include "../xaml/xaml_ending.hpp"

#include <winrt/Windows.Foundation.Collections.h>

#include <chrono>
#include <utility>

namespace ampify::win {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

namespace {

constexpr auto kHeldFor = std::chrono::milliseconds(400);  // WinUI asked for the close 15 ms after the selection

}  // namespace

std::vector<xaml::UIElement> ShownInPaneHeader(const controls::NavigationView& navigation) {
    std::vector<xaml::UIElement> shown;
    auto header = navigation.PaneHeader().try_as<controls::Panel>();
    if (!header) return shown;
    for (const xaml::UIElement& child : header.Children()) {
        if (child.Visibility() == xaml::Visibility::Visible) shown.push_back(child);
    }
    return shown;
}

void ShowAgain(const std::vector<xaml::UIElement>& elements) {
    for (const xaml::UIElement& element : elements) {
        if (element.Visibility() != xaml::Visibility::Visible) element.Visibility(xaml::Visibility::Visible);
    }
}

std::shared_ptr<PaneHold> PaneHold::On(const controls::NavigationView& navigation) {
    std::shared_ptr<PaneHold> hold(new PaneHold(navigation));
    hold->Listen();
    return hold;
}

void PaneHold::Listen() {
    std::weak_ptr<PaneHold> weak = weak_from_this();
    m_opening = m_navigation.PaneOpening([weak](auto const&, auto const&) noexcept {
        try {
            if (auto live = weak.lock()) live->m_header = ShownInPaneHeader(live->m_navigation);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    m_closing = m_navigation.PaneClosing(
        [weak](controls::NavigationView const&, controls::NavigationViewPaneClosingEventArgs const& args) noexcept {
            try {
                auto live = weak.lock();
                if (!live || !live->m_held) return;
                args.Cancel(true);
                live->Reopen();
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    m_open = m_navigation.RegisterPropertyChangedCallback(
        controls::NavigationView::IsPaneOpenProperty(),
        [weak](xaml::DependencyObject const&, xaml::DependencyProperty const&) noexcept {
            try {
                auto live = weak.lock();
                if (live && !live->m_held && !live->m_navigation.IsPaneOpen()) live->m_spent = false;
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
}

// WinUI turns IsPaneOpen off before its SplitView asks, so the refused close leaves the pane laid out closed: it opens
// again once every handler has run, Apple's own included.
void PaneHold::Reopen() {
    TryEnqueueUi(m_navigation.DispatcherQueue(), [weak = weak_from_this()] {
        auto live = weak.lock();
        if (!live || !live->m_navigation) return;
        if (!live->m_navigation.IsPaneOpen()) live->m_navigation.IsPaneOpen(true);
        ShowAgain(live->m_header);
    });
}

void PaneHold::EntrySelected(std::function<void()> after) {
    const bool folds = m_navigation.IsPaneOpen() && m_navigation.DisplayMode() != controls::NavigationViewDisplayMode::Expanded;
    if (!folds || m_spent) {
        TryEnqueueUi(m_navigation.DispatcherQueue(), [after = std::move(after)] { after(); });
        return;
    }
    m_held = true;
    m_spent = true;
    m_timer = m_navigation.DispatcherQueue().CreateTimer();
    m_timer.Interval(kHeldFor);
    m_timer.IsRepeating(false);
    OnUiTick(m_timer, [weak = weak_from_this(), after = std::move(after)](auto const&, auto const&) {
        if (auto live = weak.lock()) live->m_held = false;
        after();
    });
    m_timer.Start();
}

void PaneHold::Release() noexcept {
    try {
        if (m_timer) m_timer.Stop();
        if (auto navigation = std::exchange(m_navigation, nullptr)) {
            navigation.PaneOpening(m_opening);
            navigation.PaneClosing(m_closing);
            navigation.UnregisterPropertyChangedCallback(controls::NavigationView::IsPaneOpenProperty(), m_open);
        }
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    m_header.clear();
    m_held = false;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
