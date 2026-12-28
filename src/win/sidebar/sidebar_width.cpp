#if defined(AMPIFY_WITH_XAML)

#include "sidebar_width.hpp"
#include "../xaml/xaml_ending.hpp"

#include "../system/win_common.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "../xaml/xaml_chrome.hpp"

#include "../../core/base/journal.hpp"
#include "../../core/base/settings.hpp"
#include "../../core/base/settings_catalog.hpp"
#include "../../core/ui/sidebar_width.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <atomic>
#include <cmath>
#include <string>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace media = winrt::Microsoft::UI::Xaml::Media;
using winrt::Windows::Foundation::IInspectable;

constexpr wchar_t kPaneName[] = L"PaneRoot";
constexpr wchar_t kGripName[] = L"AMPIFY_SidebarGrip";
constexpr wchar_t kPagesName[] = L"ContentSplitView";  // the pages and the right pane (lyrics, Up Next, panels)
constexpr double kGripWidth = 6;      // the band at the pane's right edge that takes the drag
constexpr int kGripAbove = 100;       // over Apple's rows of the pane
constexpr int kAllRows = 100;         // the band spans every row of Apple's grid
constexpr int kSearchDepth = 40;
constexpr winrt::Windows::UI::Color kClear{0, 0, 0, 0};          // still takes the pointer
constexpr winrt::Windows::UI::Color kShown{0x40, 0x80, 0x80, 0x80};  // a grey line under the pointer, on light and dark

std::atomic<int> g_width{kSidebarWidthApple};

struct State {
    Journal* journal = nullptr;
    winrt::weak_ref<controls::NavigationView> navigation;  // Apple's own: a weak reference resolves
    winrt::weak_ref<controls::Grid> pane;                  // Apple's Grid#PaneRoot, which holds the handle
    controls::Border grip{nullptr};  // Ampify's, held strong (a weak reference to it never resolves)
    double appleWidth = 0;           // the pane's width before Ampify set one
    bool changed = false;            // Ampify set the width, so turning it off gives Apple's back
    bool dragging = false;
    bool moved = false;  // a click alone on the edge keeps the width as it is, Apple's or the user's
    double startX = 0;
    double startWidth = 0;
    double outwards = 1;  // the way the pane widens in the window: negative once mirrored
    bool told = false;
    bool foldStale = false;  // the width changed: the folded pane's clip is worked out again (FoldAgain)
    // The page area, held at its width while the edge is dragged (HoldPages), and its own values to give back.
    winrt::weak_ref<controls::SplitView> pages;
    IInspectable pagesWidth{nullptr};
    IInspectable pagesAlignment{nullptr};
};

// Never destroyed: XAML objects are released on the interface thread only, never by a static destructor.
State& TheState() {
    static State* state = new State();
    return *state;
}

template <typename T>
T FindFirst(const xaml::DependencyObject& root, std::wstring_view name, int depth) {
    if (!root || depth > kSearchDepth) return nullptr;
    int count = media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(root, i);
        if (auto found = child.try_as<T>()) {
            auto element = child.try_as<xaml::FrameworkElement>();
            if (name.empty() || (element && element.Name() == name)) return found;
        }
        if (T deeper = FindFirst<T>(child, name, depth + 1)) return deeper;
    }
    return nullptr;
}

// The width goes to settings.txt, which brings it back through SetSidebarWidth: "" gives Apple's back.
void Store(int width) {
    State& state = TheState();
    std::string error;
    const std::string value = width == kSidebarWidthApple ? std::string() : std::to_string(width);
    const bool written = Settings::UpdateFile(KitDirectory() / "settings.txt", kSidebarWidthKey, value, error);
    g_width.store(width);
    if (state.journal) {
        state.journal->Write("Sidebar: width " + (value.empty() ? std::string("given back to Apple") : value) +
                             (written ? "" : ", not written " + error));
    }
}

// A page laid out again at each width of the drag cost Apple Music 0.4 to 1.2 s a step, and the edge lagged far behind
// the pointer: while the edge is dragged, the page area keeps its width and only moves, and it takes the new width
// once, when the edge is let go. The player bar is not in it, and follows the edge.
void HoldPages(State& state, const controls::NavigationView& navigation) {
    auto pages = FindFirst<controls::SplitView>(navigation, kPagesName, 0);
    if (!pages || pages.ActualWidth() <= 0) return;
    state.pages = winrt::make_weak(pages);
    state.pagesWidth = pages.ReadLocalValue(xaml::FrameworkElement::WidthProperty());
    state.pagesAlignment = pages.ReadLocalValue(xaml::FrameworkElement::HorizontalAlignmentProperty());
    pages.Width(pages.ActualWidth());
    pages.HorizontalAlignment(xaml::HorizontalAlignment::Left);
}

void GiveBackOne(const xaml::DependencyObject& element, const xaml::DependencyProperty& property, IInspectable& value) {
    if (value == xaml::DependencyProperty::UnsetValue()) {
        element.ClearValue(property);
    } else {
        element.SetValue(property, value);
    }
    value = nullptr;
}

void ReleasePages(State& state) {
    auto pages = state.pages.get();
    state.pages = nullptr;
    if (!pages) return;
    GiveBackOne(pages, xaml::FrameworkElement::WidthProperty(), state.pagesWidth);
    GiveBackOne(pages, xaml::FrameworkElement::HorizontalAlignmentProperty(), state.pagesAlignment);
}

void EndDrag(const controls::Border& grip, const xaml::Input::PointerRoutedEventArgs& args) {
    State& state = TheState();
    if (!state.dragging) return;
    state.dragging = false;
    ReleasePages(state);
    grip.ReleasePointerCapture(args.Pointer());
    grip.Background(media::SolidColorBrush(kClear));
    if (!state.moved) return;
    auto navigation = state.navigation.get();
    if (!navigation) return;
    // The steps Apple Music was too busy to take come together here: the edge lands where the pointer was let go.
    const double x = args.GetCurrentPoint(nullptr).Position().X;
    navigation.OpenPaneLength(DraggedSidebarWidth(state.startWidth, x - state.startX, state.outwards));
    Store(static_cast<int>(std::lround(navigation.OpenPaneLength())));
}

// Folded, the SplitView keeps the clip it worked out from the open width as the fold began: another width set since then
// cut the column of icons (21 off its 48, a window opened narrow). Its state is entered again, without a transition.
// False while the fold still runs: the next pass tries again.
bool FoldAgain(const controls::NavigationView& navigation) {
    auto split = FindFirst<controls::SplitView>(navigation, L"RootSplitView", 0);
    if (!split || media::VisualTreeHelper::GetChildrenCount(split) == 0) return false;
    if (split.IsPaneOpen()) return true;  // the next fold reads the new width
    auto root = media::VisualTreeHelper::GetChild(split, 0).try_as<xaml::FrameworkElement>();
    if (!root) return false;
    for (const xaml::VisualStateGroup& group : xaml::VisualStateManager::GetVisualStateGroups(root)) {
        if (group.Name() != L"DisplayModeStates") continue;
        const winrt::hstring state = group.CurrentState() ? group.CurrentState().Name() : winrt::hstring();
        if (state == L"Closed") return true;
        if (state != L"ClosedCompactLeft" && state != L"ClosedCompactRight") return false;
        xaml::VisualStateManager::GoToState(split, L"Closed", false);
        xaml::VisualStateManager::GoToState(split, state, false);
        return true;
    }
    return true;
}

void SetOpenWidth(State& state, const controls::NavigationView& navigation, double width) {
    navigation.OpenPaneLength(width);
    state.foldStale = true;
}

void Handle(const xaml::Input::PointerRoutedEventArgs& args, void (*act)(const xaml::Input::PointerRoutedEventArgs&)) {
    try {
        act(args);
    } catch (...) {
        // A handler runs inside Apple Music's XAML frame: nothing may escape it.
    }
}

controls::Border MakeGrip() {
    controls::Border grip;
    grip.Name(kGripName);
    grip.Width(kGripWidth);
    grip.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    grip.VerticalAlignment(xaml::VerticalAlignment::Stretch);
    grip.Background(media::SolidColorBrush(kClear));
    controls::Grid::SetRowSpan(grip, kAllRows);
    controls::Canvas::SetZIndex(grip, kGripAbove);
    xaml::Automation::AutomationProperties::SetAccessibilityView(grip, xaml::Automation::Peers::AccessibilityView::Raw);
    // ProtectedCursor is protected: reached through its interface, as WinUI's own controls set theirs.
    grip.as<xaml::IUIElementProtected>().ProtectedCursor(
        winrt::Microsoft::UI::Input::InputSystemCursor::Create(winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast));
    grip.PointerEntered([](IInspectable const& sender, xaml::Input::PointerRoutedEventArgs const&) noexcept {
        try {
            if (auto band = sender.try_as<controls::Border>()) band.Background(media::SolidColorBrush(kShown));
        } catch (...) {
        }
    });
    grip.PointerExited([](IInspectable const& sender, xaml::Input::PointerRoutedEventArgs const&) noexcept {
        try {
            if (auto band = sender.try_as<controls::Border>(); band && !TheState().dragging) {
                band.Background(media::SolidColorBrush(kClear));
            }
        } catch (...) {
        }
    });
    grip.PointerPressed([](IInspectable const& sender, xaml::Input::PointerRoutedEventArgs const& args) noexcept {
        try {
            State& state = TheState();
            auto navigation = state.navigation.get();
            auto band = sender.try_as<controls::Border>();
            if (!navigation || !band || !band.CapturePointer(args.Pointer())) return;
            state.dragging = true;
            state.moved = false;
            state.startX = args.GetCurrentPoint(nullptr).Position().X;
            state.startWidth = navigation.OpenPaneLength();
            media::GeneralTransform toWindow = band.TransformToVisual(nullptr);
            state.outwards = toWindow.TransformPoint({1, 0}).X - toWindow.TransformPoint({0, 0}).X;
            args.Handled(true);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    grip.PointerMoved([](IInspectable const&, xaml::Input::PointerRoutedEventArgs const& args) noexcept {
        Handle(args, [](const xaml::Input::PointerRoutedEventArgs& moved) {
            State& state = TheState();
            auto navigation = state.navigation.get();
            if (!state.dragging || !navigation) return;
            if (!state.changed) state.appleWidth = navigation.OpenPaneLength();
            state.changed = true;
            if (!state.moved) HoldPages(state, navigation);  // the first step: a click alone holds nothing
            state.moved = true;
            const double x = moved.GetCurrentPoint(nullptr).Position().X;
            navigation.OpenPaneLength(DraggedSidebarWidth(state.startWidth, x - state.startX, state.outwards));
            moved.Handled(true);
        });
    });
    auto end = [](IInspectable const& sender, xaml::Input::PointerRoutedEventArgs const& args) noexcept {
        try {
            if (auto band = sender.try_as<controls::Border>()) EndDrag(band, args);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    grip.PointerReleased(end);
    grip.PointerCaptureLost(end);
    grip.DoubleTapped([](IInspectable const&, xaml::Input::DoubleTappedRoutedEventArgs const& args) noexcept {
        try {
            State& state = TheState();
            if (auto navigation = state.navigation.get(); navigation && state.changed) {
                navigation.OpenPaneLength(state.appleWidth);
                state.changed = false;
            }
            Store(kSidebarWidthApple);
            args.Handled(true);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return grip;
}

// The handle sits in Apple's pane, at its right edge, and only while the pane is open: folded, the pane's edge is
// the column of icons, which keeps Apple's width.
void KeepGrip(State& state, const controls::NavigationView& navigation) {
    if (!state.grip) state.grip = MakeGrip();
    auto parent = media::VisualTreeHelper::GetParent(state.grip).try_as<controls::Panel>();
    auto pane = state.pane.get();
    const bool inPlace = pane && parent &&
                         winrt::get_abi(parent.as<winrt::Windows::Foundation::IUnknown>()) ==
                             winrt::get_abi(pane.as<winrt::Windows::Foundation::IUnknown>());
    if (!inPlace) {
        // Searched again only when Apple built a new pane: the walk goes through the whole window.
        pane = FindFirst<controls::Grid>(navigation, kPaneName, 0);
        if (!pane) return;
        state.pane = winrt::make_weak(pane);
        if (parent) {
            std::uint32_t at = 0;
            if (parent.Children().IndexOf(state.grip, at)) parent.Children().RemoveAt(at);
        }
        pane.Children().Append(state.grip);
    }
    const auto shown = navigation.IsPaneOpen() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (state.grip.Visibility() != shown) state.grip.Visibility(shown);
}

}  // namespace

void SetSidebarWidth(int width) noexcept {
    g_width.store(SidebarWidthOf(width));
}

void KeepSidebarWidth(Journal& journal) noexcept {
    try {
        State& state = TheState();
        state.journal = &journal;
        auto navigation = state.navigation.get();
        if (!navigation || !navigation.IsLoaded()) {
            xaml::Window window = AppWindowOf(WindowRole::Main);
            xaml::UIElement content = window ? window.Content() : nullptr;
            navigation = content ? FindFirst<controls::NavigationView>(content, L"", 0) : nullptr;
            if (!navigation) return;
            state.navigation = winrt::make_weak(navigation);
            state.changed = false;  // a new NavigationView starts at Apple's width
        }
        KeepGrip(state, navigation);
        if (state.dragging) return;
        if (state.foldStale) state.foldStale = !FoldAgain(navigation);
        const int wanted = g_width.load();
        if (wanted == kSidebarWidthApple) {
            if (state.changed) SetOpenWidth(state, navigation, state.appleWidth);
            state.changed = false;
            return;
        }
        if (std::abs(navigation.OpenPaneLength() - wanted) < 0.5) return;
        if (!state.changed) state.appleWidth = navigation.OpenPaneLength();
        state.changed = true;
        SetOpenWidth(state, navigation, wanted);
        if (!state.told) journal.Write("Sidebar: " + std::to_string(wanted) + " pixels wide, as dragged");
        state.told = true;
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
