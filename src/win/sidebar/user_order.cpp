#include "user_order.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <windows.h>  // before the projection, as in the PCH: one macro state for the whole file (the CI builds without it)
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

#include <functional>
#include <mutex>
#include <string_view>
#include <utility>

#include "../../core/ui/user_order.hpp"
#include "../system/win_common.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/tree_search.hpp"
#include "sidebar_selection.hpp"
#include "../../core/ui/apple_names.hpp"
#include "../../core/ui/own_names.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace automation = xaml::Automation;
using Inspectables = winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable>;

// The panels whose children the user orders, by their name in the main window: the playback bar's right panel
// (names.md) and the one Ampify puts in the sidebar's footer for the entries it adds (ui_service_sidebar.cpp).
enum Ordered { kPlaybar, kSidebarAdded, kOrderedCount };
constexpr const wchar_t* kPanelNames[kOrderedCount] = {apple_ui::wide::kToggleButtons, own_ui::kSidebarEntries};
constexpr std::string_view kAmpifyPrefix = own_ui::kPrefix;
constexpr std::string_view kPlaybarMoreKey = "AMPIFY_ampify_playbar-more";  // MakePlaybarMore
constexpr std::size_t kSearchLimit = 4000;
constexpr std::size_t kLabelSearchLimit = 30;
constexpr int kSearchEvery = 4;  // keep passes between two searches while the panel is missing

std::mutex g_mutex;
std::vector<std::string> g_wanted[kOrderedCount];  // apple.order.playbar, apple.order.sidebarEntries
std::vector<std::string> g_first[kOrderedCount];   // each panel's keys before the first move
std::vector<std::string> g_appleSidebar;           // the sidebar's keys before the theme engine's first move

struct Kept {
    winrt::weak_ref<controls::Panel> panels[kOrderedCount];
    int ticks[kOrderedCount] = {};
    std::function<void()> playbarMoved;
};

Kept& State() {
    static Kept* state = new Kept();  // XAML references: released with the process
    return *state;
}

std::string Utf8(winrt::hstring const& text) { return winrt::to_string(text); }

xaml::UIElement MainRoot() {
    xaml::Window window = AppWindowOf(WindowRole::Main);
    return window ? window.Content().try_as<xaml::UIElement>() : nullptr;
}

controls::Panel PanelOf(Ordered which, bool search) {
    Kept& state = State();
    if (auto panel = state.panels[which].get(); panel && panel.XamlRoot()) return panel;
    if (!search) return nullptr;
    xaml::UIElement root = MainRoot();
    if (!root) return nullptr;
    auto panel = FindBreadthFirst<controls::Panel>(root, kSearchLimit,
                                            [which](auto const& p) { return p.Name() == kPanelNames[which]; });
    state.panels[which] = panel ? winrt::make_weak(panel) : winrt::weak_ref<controls::Panel>{};
    return panel;
}

// An Ampify button is named AMPIFY_<element>_control-<n>, n counting every control made since start.
std::string ButtonKey(const xaml::UIElement& child) {
    auto element = child.try_as<xaml::FrameworkElement>();
    std::string name = element ? Utf8(element.Name()) : std::string();
    if (name.starts_with(kAmpifyPrefix)) {
        if (std::size_t control = name.rfind("_control-"); control != std::string::npos) name.resize(control);
    }
    if (!name.empty()) return name;
    std::string type = Utf8(winrt::get_class_name(child));
    return type.substr(type.rfind('.') + 1);  // npos + 1 is 0: a type without a namespace stays whole
}

// What a group of buttons says: the names of the buttons in it, joined.
std::string ButtonsLabel(const xaml::UIElement& child) {
    std::string label;
    VisitWhileQueueUnder(child, kLabelSearchLimit, [&](const xaml::DependencyObject& node) {
        auto button = node.try_as<controls::Primitives::ButtonBase>();
        if (!button) return TreeStep::Into;
        std::string name = Utf8(automation::AutomationProperties::GetName(button));
        if (name.empty()) {
            auto tip = controls::ToolTipService::GetToolTip(button);
            auto text = tip.try_as<winrt::Windows::Foundation::IReference<winrt::hstring>>();
            if (text) name = Utf8(text.Value());
        }
        if (!name.empty()) label += (label.empty() ? "" : " + ") + name;
        return TreeStep::Past;  // a button's own parts are not other buttons
    });
    return label;
}

std::string ItemLabel(const controls::NavigationViewItemBase& item) {
    std::string label = Utf8(automation::AutomationProperties::GetName(item));
    if (label.empty()) {
        if (auto text = item.Content().try_as<winrt::Windows::Foundation::IReference<winrt::hstring>>()) {
            label = Utf8(text.Value());
        }
    }
    return label;
}

}  // namespace

std::vector<OrderEntry> SidebarEntries() noexcept {
    std::vector<OrderEntry> entries;
    try {
        xaml::UIElement root = MainRoot();
        auto navigation = root ? FindBreadthFirst<controls::NavigationView>(root, kSearchLimit, [](auto const&) { return true; })
                               : nullptr;
        if (!navigation) return entries;
        // Apple Music fills its sidebar from MenuItemsSource: the entries are then the containers shown for it.
        std::vector<winrt::Windows::Foundation::IInspectable> objects;
        for (const auto& object : navigation.MenuItems()) objects.push_back(object);
        if (objects.empty()) {
            if (auto source = navigation.MenuItemsSource().try_as<Inspectables>()) {
                for (const auto& data : source) objects.push_back(navigation.ContainerFromMenuItem(data));
            }
        }
        for (const auto& object : objects) {
            auto item = object.try_as<controls::NavigationViewItemBase>();
            if (!item || item.try_as<controls::NavigationViewItemSeparator>()) continue;
            const std::string key = EntryKey(item);
            if (key.empty()) continue;  // nothing stable to write it with
            std::string label = ItemLabel(item);
            entries.push_back({key, label.empty() ? key : label, item});
        }
    } catch (...) {
    }
    return entries;
}

namespace {

// The children of an ordered panel, as they stand now; `ampifyOnly` leaves out what Ampify did not add (the
// separator Apple had in the sidebar's footer).
std::vector<OrderEntry> EntriesOf(Ordered which, bool ampifyOnly) noexcept {
    std::vector<OrderEntry> entries;
    try {
        controls::Panel panel = PanelOf(which, true);
        if (!panel) return entries;
        for (const xaml::UIElement& child : panel.Children()) {
            std::string key = ButtonKey(child);
            if (key == kPlaybarMoreKey || (ampifyOnly && !key.starts_with(kAmpifyPrefix))) continue;
            std::string label = ButtonsLabel(child);
            entries.push_back({key, label.empty() ? key : label, child.try_as<xaml::FrameworkElement>()});
        }
    } catch (...) {
    }
    return entries;
}

void SetOrder(Ordered which, std::vector<std::string> keys) noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_wanted[which] = std::move(keys);
}

std::vector<std::string> FirstOrder(Ordered which) noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_first[which];
}

// Puts the panel's children in the wanted order; with no order, in the one they had before the first move.
void KeepOrder(Ordered which) noexcept {
    try {
        std::vector<std::string> wanted;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            wanted = g_wanted[which].empty() ? g_first[which] : g_wanted[which];
        }
        std::erase(wanted, kPlaybarMoreKey);  // always last (FoldPlaybarButtons)
        if (wanted.empty()) return;
        Kept& state = State();
        controls::Panel panel = PanelOf(which, state.ticks[which]++ % kSearchEvery == 0);
        if (!panel) return;
        auto children = panel.Children();
        std::vector<xaml::UIElement> items;
        std::vector<std::string> keys;
        for (const xaml::UIElement& child : children) {
            items.push_back(child);
            keys.push_back(ButtonKey(child));
        }
        std::vector<std::size_t> order = UserOrder(keys, wanted);
        bool moves = false;
        for (std::size_t place = 0; place < order.size() && !moves; place++) moves = order[place] != place;
        if (!moves) return;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_first[which].empty()) g_first[which] = keys;
        }
        if (!panel.ChildrenTransitions()) {  // the children slide to their new places
            xaml::Media::Animation::TransitionCollection transitions;
            transitions.Append(xaml::Media::Animation::RepositionThemeTransition());
            panel.ChildrenTransitions(transitions);
        }
        for (uint32_t place = 0; place < order.size(); place++) {
            uint32_t now = 0;
            if (!children.IndexOf(items[order[place]], now) || now == place) continue;
            children.Move(now, place);
        }
        if (which == kPlaybar && state.playbarMoved) state.playbarMoved();
    } catch (...) {
        // The panel left the tree for a moment: the next pass finds it again.
    }
}

}  // namespace

std::vector<OrderEntry> PlaybarEntries() noexcept { return EntriesOf(kPlaybar, false); }
std::vector<OrderEntry> SidebarAddedEntries() noexcept { return EntriesOf(kSidebarAdded, true); }

void SetPlaybarOrder(std::vector<std::string> keys) noexcept { SetOrder(kPlaybar, std::move(keys)); }
void SetSidebarAddedOrder(std::vector<std::string> keys) noexcept { SetOrder(kSidebarAdded, std::move(keys)); }

void KeepPlaybarOrder() noexcept { KeepOrder(kPlaybar); }
void KeepSidebarAddedOrder() noexcept { KeepOrder(kSidebarAdded); }
void OnPlaybarMoved(std::function<void()> act) { State().playbarMoved = std::move(act); }

void NoteSidebarOrder(const std::vector<std::string>& keys) noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_appleSidebar.empty()) g_appleSidebar = keys;
}

std::vector<std::string> AppleSidebarOrder() noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_appleSidebar;
}

std::vector<std::string> ApplePlaybarOrder() noexcept { return FirstOrder(kPlaybar); }
std::vector<std::string> FirstSidebarAddedOrder() noexcept { return FirstOrder(kSidebarAdded); }

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
