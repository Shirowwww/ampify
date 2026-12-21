#if defined(AMPIFY_WITH_XAML)

#include "drop_highlight.hpp"

#include "../system/win_common.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "../xaml/xaml_chrome.hpp"
#include "../ui/ui_renderer.hpp"

#include "../../core/base/journal.hpp"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace comp = winrt::Microsoft::UI::Composition;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
using winrt::Windows::ApplicationModel::DataTransfer::DataPackageOperation;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Numerics::float2;

constexpr wchar_t kPlaylistsId[] = L"Sidebar_Header_Playlists";
constexpr wchar_t kPillName[] = L"LayoutRoot";  // the rounded shape of an entry, in its presenter
constexpr int kSearchDepth = 40;
constexpr int kPillDepth = 4;
constexpr float kStroke = 2;
constexpr std::uint8_t kFillAlpha = 0x40;  // over the entry's text, which stays readable through it

struct State {
    Journal* journal = nullptr;
    winrt::weak_ref<xaml::UIElement> content;  // the window's; Apple's own: a weak reference resolves
    winrt::weak_ref<controls::NavigationViewItem> group;  // Playlists
    ElementMap<controls::NavigationViewItem, bool> heard;  // its entries that have the handlers
    // The lit entry and its row, held strong while lit: a weak reference to a part of a template that nobody else holds
    // stops resolving at once, and the light then stayed on.
    controls::NavigationViewItem lit{nullptr};
    controls::Grid pill{nullptr};
    comp::Visual light{nullptr};
    IInspectable pressed{nullptr};
    IInspectable over{nullptr};
    IInspectable left{nullptr};
    bool told = false;
};

// Never destroyed: XAML objects are released on the interface thread only, never by a static destructor.
State& TheState() {
    static State* state = new State();
    return *state;
}

template <typename T>
T FindFirst(const xaml::DependencyObject& root, std::wstring_view name, int depth) {
    if (!root || depth <= 0) return nullptr;
    const int count = media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(root, i);
        if (auto found = child.try_as<T>()) {
            auto element = child.try_as<xaml::FrameworkElement>();
            if (name.empty() || (element && element.Name() == name)) return found;
        }
        if (T deeper = FindFirst<T>(child, name, depth - 1)) return deeper;
    }
    return nullptr;
}

// The rounded row of the entry when the drag is on it, null elsewhere: a group hears the drags over its playlists too.
controls::Grid RowUnder(const controls::NavigationViewItem& entry, const xaml::DragEventArgs& args) {
    auto row = entry ? FindFirst<controls::Grid>(entry, kPillName, kPillDepth) : nullptr;
    if (!row) return nullptr;
    const auto at = args.GetPosition(row);
    return at.X >= 0 && at.Y >= 0 && at.X < row.ActualWidth() && at.Y < row.ActualHeight() ? row : nullptr;
}

controls::NavigationViewItem FindPlaylists(const xaml::DependencyObject& root, int depth) {
    if (depth <= 0) return nullptr;
    const int count = media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(root, i);
        if (auto entry = child.try_as<controls::NavigationViewItem>();
            entry && xaml::Automation::AutomationProperties::GetAutomationId(entry) == kPlaylistsId) {
            return entry;
        }
        if (auto deeper = FindPlaylists(child, depth - 1)) return deeper;
    }
    return nullptr;
}

// WinUI tells a drag to the entries it is on and to nothing around them: a handler on the pane hears nothing, so each
// playlist has its own. Only the playlists: an entry Apple does not listen to (Albums) would look, once heard by
// Ampify, as if it took the song.
void HearTargets(State& state, const xaml::DependencyObject& root, int depth) {
    if (depth <= 0) return;
    const int count = media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(root, i);
        auto element = child.try_as<controls::NavigationViewItem>();
        if (element && element.AllowDrop() && !state.heard.Find(element)) {
            element.AddHandler(xaml::UIElement::DragEnterEvent(), state.over, true);
            element.AddHandler(xaml::UIElement::DragOverEvent(), state.over, true);
            element.AddHandler(xaml::UIElement::DragLeaveEvent(), state.left, true);
            element.AddHandler(xaml::UIElement::DropEvent(), state.left, true);
            state.heard.Add(element, true);
        }
        HearTargets(state, child, depth - 1);
    }
}

void HearPlaylists(State& state) {
    auto group = state.group.get();
    if (!group || !group.IsLoaded()) {
        auto content = state.content.get();
        group = content ? FindPlaylists(content, kSearchDepth) : nullptr;
        if (!group) return;
        state.group = winrt::make_weak(group);
    }
    state.heard.Sweep();
    HearTargets(state, group, kSearchDepth);
}

void PutOut(State& state) {
    if (state.light) state.light.IsVisible(false);  // taken off the row alone, it stayed on screen until the next redraw
    state.light = nullptr;
    if (state.pill) xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(state.pill, nullptr);
    state.pill = nullptr;
    state.lit = nullptr;
}

// Drawn over the entry by the compositor: neither Apple's states nor a theme's rules write there, so there is nothing
// to give back but the visual itself.
void Light(State& state, const controls::NavigationViewItem& entry, const controls::Grid& pill) {
    if (state.lit == entry) return;
    PutOut(state);
    auto accent = ThemeResource(L"AccentFillColorDefaultBrush").try_as<media::SolidColorBrush>();
    if (!accent) return;
    const float2 size{static_cast<float>(pill.ActualWidth()), static_cast<float>(pill.ActualHeight())};
    if (size.x <= kStroke || size.y <= kStroke) return;

    const comp::Compositor compositor = xaml::Hosting::ElementCompositionPreview::GetElementVisual(pill).Compositor();
    auto outline = compositor.CreateRoundedRectangleGeometry();
    outline.Offset({kStroke / 2, kStroke / 2});
    outline.Size({size.x - kStroke, size.y - kStroke});
    const float radius = std::max(0.0f, static_cast<float>(pill.CornerRadius().TopLeft) - kStroke / 2);
    outline.CornerRadius({radius, radius});
    auto shape = compositor.CreateSpriteShape(outline);
    auto colour = accent.Color();
    shape.StrokeBrush(compositor.CreateColorBrush(colour));
    shape.StrokeThickness(kStroke);
    colour.A = kFillAlpha;
    shape.FillBrush(compositor.CreateColorBrush(colour));
    auto light = compositor.CreateShapeVisual();
    light.Size(size);
    light.Shapes().Append(shape);

    xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(pill, light);
    state.pill = pill;
    state.light = light;
    state.lit = entry;
    HearPlaylists(state);  // the entries the list made since the press, as it scrolled
    if (!state.told && state.journal) state.journal->Write("Sidebar: the entry under a dragged song is lit");
    state.told = true;
}

void MakeHandlers(State& state) {
    if (state.over) return;
    // Heard after Apple's own handler, which says whether the entry takes the song.
    state.over = winrt::box_value(xaml::DragEventHandler([](IInspectable const& sender, xaml::DragEventArgs const& args) noexcept {
        try {
            State& live = TheState();
            auto entry = sender.try_as<controls::NavigationViewItem>();
            auto row = RowUnder(entry, args);
            if (row && args.AcceptedOperation() != DataPackageOperation::None) {
                Light(live, entry, row);
            } else if (row || live.lit == entry) {
                PutOut(live);
            }
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    }));
    state.left = winrt::box_value(xaml::DragEventHandler([](IInspectable const& sender, xaml::DragEventArgs const&) noexcept {
        try {
            State& live = TheState();
            if (live.lit == sender.try_as<controls::NavigationViewItem>()) PutOut(live);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    }));
    // Every drag starts with a press: the targets are looked for then, rather than at each pass over the window.
    state.pressed = winrt::box_value(
        xaml::Input::PointerEventHandler([](IInspectable const&, xaml::Input::PointerRoutedEventArgs const&) noexcept {
            try {
                HearPlaylists(TheState());
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        }));
}

}  // namespace

void KeepDropHighlight(Journal& journal) noexcept {
    try {
        State& state = TheState();
        state.journal = &journal;
        xaml::Window window = AppWindowOf(WindowRole::Main);
        xaml::UIElement content = window ? window.Content() : nullptr;
        if (!content || state.content.get() == content) return;
        MakeHandlers(state);
        content.AddHandler(xaml::UIElement::PointerPressedEvent(), state.pressed, true);
        state.content = winrt::make_weak(content);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
