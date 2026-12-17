#pragma once
// The accent pill of a NavigationView crosses the entries between the old one and the new one.
// WinUI means it to: it stretches the pills of both entries over the whole way, one on the other. But since 2.6 each
// entry cuts what leaves its rounded corners (microsoft-ui-xaml #5332, #6961), and a click during the move breaks it:
// WinUI measures the next way from where the pills are on this one, and the end of this one ends the next. So the new
// entry's own pill makes the same move alone, held outside those corners, in its entry's root, until it is in place.

#if defined(AMPIFY_WITH_XAML)

#include <cstdint>
#include <memory>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace ampify {
class Journal;
}

namespace ampify::win {

// Follows one NavigationView until Leave, or until it is let go. Interface thread only.
class SelectionPill : public std::enable_shared_from_this<SelectionPill> {
public:
    static std::shared_ptr<SelectionPill> Follow(
        const winrt::Microsoft::UI::Xaml::Controls::NavigationView& navigation);
    void Leave() noexcept;

private:
    // The pill on its way: its holder went from `home` to `path`, a grid the size of `home` at the same place in
    // `root`. The move is on `path`, as WinUI writes to the pill itself.
    struct Moving {
        winrt::Microsoft::UI::Xaml::UIElement pill{nullptr};
        winrt::Microsoft::UI::Xaml::UIElement holder{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::Panel home{nullptr};
        std::uint32_t index = 0;
        winrt::Microsoft::UI::Xaml::Controls::Panel root{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::Grid path{nullptr};
    };

    void Changed(const winrt::Microsoft::UI::Xaml::Controls::NavigationView& navigation);
    bool TakeOut(const winrt::Microsoft::UI::Xaml::FrameworkElement& pill);
    void Fill(const winrt::Microsoft::UI::Xaml::FrameworkElement& before,
              const winrt::Microsoft::UI::Xaml::FrameworkElement& chosen, bool downward);
    void EndFill() noexcept;
    void PutBack() noexcept;
    void Unplaced(const winrt::Microsoft::UI::Xaml::FrameworkElement& moved) noexcept;

    // Resolves for Apple's own only: a weak reference to an element Ampify made never does.
    winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::NavigationView> m_navigation;
    winrt::event_token m_changed{};
    Moving m_moving;
    std::uint64_t m_run = 0;
    std::vector<winrt::Microsoft::UI::Xaml::UIElement> m_filled;  // holders draining or filling (Fill)
    // A holder moved since the last layout pass has no place yet: the next measure lays the tree out first.
    winrt::Microsoft::UI::Xaml::FrameworkElement m_unplaced{nullptr};
    winrt::event_token m_laidOut{};
};

// The same for Apple Music's sidebar, or a check that it is still followed, while apple.sidebarSelection asks for it.
// Interface thread only; cheap once in place.
void KeepSidebarPill(Journal& journal) noexcept;

// apple.sidebarSelection: off, the next KeepSidebarPill lets the sidebar go, and Apple moves its bar. Any thread.
void SetSidebarPill(bool crosses) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
