#if defined(AMPIFY_WITH_XAML)

#include "playlist_order.hpp"
#include "../xaml/xaml_ending.hpp"

#include "../system/win_common.hpp"
#include "../xaml/winrt_abi.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "../xaml/xaml_chrome.hpp"

#include "../../core/library/album_tracks.hpp"
#include "../../core/player/amp_abi.hpp"
#include "../../core/ui/ui_watchdog.hpp"
#include "../../core/ui/user_order.hpp"
#include "../xaml/tree_search.hpp"
#include "../player/amp_item.hpp"
#include "../player/amp_player.hpp"
#include "../../core/ui/apple_names.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace media = winrt::Microsoft::UI::Xaml::Media;
using winrt::Windows::Foundation::IInspectable;
using Items = winrt::Windows::Foundation::Collections::IVector<IInspectable>;

constexpr std::size_t kSearchLimit = 4000;
constexpr unsigned kEmptyPassesBeforeSearch = 3;

std::mutex g_mutex;
std::vector<std::string> g_wanted;

// Apple's list is never replaced: replacing it would cut the group from Apple's binding, and the playlists Apple loads
// after the start would never show (seen on 08/12/2026: an empty group). It is sorted in place instead.
struct State {
    winrt::weak_ref<controls::NavigationViewItem> group;  // Apple's own: a weak reference resolves
    void* list = nullptr;                                 // Apple's list last seen, by identity only
    std::vector<std::string> apples;                      // its names in Apple's order, as it came
    std::vector<std::string> shown;                       // its names as Ampify left them
    std::vector<std::string> settling;                    // Apple's names at the last pass, before any sorting
    bool sorted = false;                                  // Ampify changed that order
    unsigned empty = 0;                                   // passes in a row that found the group's list empty
};

State& TheState() {
    static State* state = new State();  // never destroyed: no XAML object is released by a static destructor
    return *state;
}

std::vector<std::string> Wanted() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_wanted;
}

void* Identity(const IInspectable& object) {
    return object ? winrt::get_abi(object.as<winrt::Windows::Foundation::IUnknown>()) : nullptr;
}

// The playlist's name: its model's title (ITitledComponent), else what its entry says.
std::string NameOf(const IInspectable& item) {
    if (!item) return {};
    rt::Ref model(winrt::detach_abi(item.as<winrt::Windows::Foundation::IUnknown>()));
    rt::Ref titled;
    if (rt::Query(model, rt::GuidOf(amp::kIidTitledComponent), titled)) {
        std::string title = rt::ReadString(titled, amp::slot::kTitledTitle);
        if (!title.empty()) return title;
    }
    if (auto entry = item.try_as<controls::NavigationViewItem>()) {
        return winrt::to_string(xaml::Automation::AutomationProperties::GetName(entry));
    }
    return {};
}

// The character Apple shows for "All Playlists" or "Favourite Songs"; empty for a playlist with a cover.
std::string SymbolOf(const IInspectable& item) {
    rt::Ref model(winrt::detach_abi(item.as<winrt::Windows::Foundation::IUnknown>()));
    rt::Ref entry;
    return rt::Query(model, rt::GuidOf(amp::kIidSidebarItem), entry) ? rt::ReadString(entry, amp::slot::kSidebarItemIcon) : std::string();
}

std::vector<std::string> NamesOf(const Items& items) {
    std::vector<std::string> names;
    for (const IInspectable& item : items) names.push_back(NameOf(item));
    return names;
}

// The persistent id of the playlist `item` stands for, 0 for anything else.
std::uint64_t PlaylistOf(const IInspectable& item) {
    if (!item) return 0;
    rt::Ref model(winrt::detach_abi(item.as<winrt::Windows::Foundation::IUnknown>()));
    const std::optional<LibraryItemId> id = ParseLibraryItemId(DescriptorIdentifier(ContentDescriptorOf(model)));
    return id ? id->persistent : 0;
}

// What Apple runs for a click on an entry of its sidebar, empty when `group` is not in one Ampify knows.
rt::Ref SidebarModelOf(const controls::NavigationViewItem& group) {
    const GUID sidebar = rt::GuidOf(amp::kIidSidebar);
    for (xaml::DependencyObject parent = group; parent; parent = media::VisualTreeHelper::GetParent(parent)) {
        rt::Ref element(winrt::detach_abi(parent.as<winrt::Windows::Foundation::IUnknown>()));
        rt::Ref view, object, model;
        if (!rt::Query(element, sidebar, view)) continue;
        if (SUCCEEDED(rt::CallSlot(view, amp::kSidebarViewModel, object.Put())) && object) {
            rt::Query(object, rt::GuidOf(amp::kIidSidebarViewModel), model);
        }
        return model;
    }
    return {};
}

controls::NavigationViewItem FindGroup() {
    ampify::ActivityScope activity("playlists group search");
    xaml::Window window = AppWindowOf(WindowRole::Main);
    if (!window || !window.Content()) return nullptr;
    return FindBreadthFirst<controls::NavigationViewItem>(window.Content(), kSearchLimit, [](const auto& item) {
        return xaml::Automation::AutomationProperties::GetAutomationId(item) == apple_ui::wide::kPlaylistsGroupId;
    });
}

// Apple's list of the group, the group looked for again once the sidebar was rebuilt. A list Ampify has not seen yet
// is in Apple's order: its names are kept as that order. The group may give the same list through another wrapper:
// one that reads as Ampify left it is not a new one.
Items AppleList(State& state) {
    controls::NavigationViewItem group = state.group.get();
    if (!group || !group.IsLoaded()) {  // Apple builds its sidebar again after the start: the first group is left out
        group = FindGroup();
        if (!group) return nullptr;
        state.group = winrt::make_weak(group);
    }
    Items items = group.MenuItemsSource().try_as<Items>();
    if (!items) return nullptr;
    void* list = Identity(items);
    const bool other = list != state.list;
    state.list = list;
    if (!state.sorted) {
        state.apples = NamesOf(items);  // Apple fills its list after the start: it is read as long as it is Apple's
    } else if (other) {
        if (std::vector<std::string> names = NamesOf(items); names != state.shown) {
            state.apples = std::move(names);
            state.sorted = false;
        }
    }
    return items;
}

}  // namespace

std::vector<OrderEntry> PlaylistEntries() noexcept {
    std::vector<OrderEntry> entries;
    try {
        Items items = AppleList(TheState());
        if (!items) return entries;
        for (const IInspectable& item : items) {
            const std::string name = NameOf(item);
            if (!name.empty()) entries.push_back({name, name, nullptr, item, SymbolOf(item)});
        }
    } catch (...) {
        // The sidebar may be between two lists: the settings page shows none this time.
    }
    return entries;
}

std::vector<std::string> ApplePlaylistOrder() noexcept {
    try {
        State& state = TheState();
        if (!AppleList(state)) return {};
        std::vector<std::string> keys = state.apples;
        std::erase(keys, std::string());
        return keys;
    } catch (...) {
        return {};
    }
}

bool OpenPlaylistPage(std::uint64_t playlist) noexcept {
    try {
        State& state = TheState();
        Items items = playlist ? AppleList(state) : nullptr;
        rt::Ref sidebar = items ? SidebarModelOf(state.group.get()) : rt::Ref();
        if (!sidebar) return false;
        for (const IInspectable& item : items) {
            if (PlaylistOf(item) != playlist) continue;
            return SUCCEEDED(rt::CallSlot(sidebar, amp::kSidebarViewModelItemInvoked, winrt::get_abi(item)));
        }
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame; the sidebar may be between two lists.
    }
    return false;
}

void SetPlaylistOrder(std::vector<std::string> keys) noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_wanted = std::move(keys);
}

void KeepPlaylistOrder() noexcept {
    try {
        State& state = TheState();
        const std::vector<std::string> wanted = Wanted();
        if (wanted.empty() && !state.sorted) return;  // nothing chosen, nothing to put back: no search either
        Items items = AppleList(state);
        if (!items || items.Size() == 0) {
            // Not filled yet, or a group Apple no longer shows: looked for again, every few passes only (a library
            // with no playlist at all would otherwise walk the window each pass).
            if (++state.empty % kEmptyPassesBeforeSearch == 0) state.group = nullptr;
            return;
        }
        state.empty = 0;
        // Apple fills its list in bursts after the start: Apple's order is taken, and the list sorted, once it held
        // still for a pass, or "Apple's order" would miss the playlists that came later.
        if (!state.sorted && state.apples != state.settling) {
            state.settling = state.apples;
            return;
        }
        // No order any more: Apple's comes back, the playlists Apple added since keeping their place.
        const std::vector<std::string>& target = wanted.empty() ? state.apples : wanted;
        std::vector<std::string> names = NamesOf(items);
        std::vector<std::size_t> order = UserOrder(names, target);
        bool moves = false;
        for (std::size_t place = 0; place < order.size() && !moves; place++) moves = order[place] != place;
        if (moves) {
            std::vector<IInspectable> now(items.begin(), items.end());
            std::vector<IInspectable> sorted;
            std::vector<std::string> sortedNames;
            for (std::size_t index : order) {
                sorted.push_back(now[index]);
                sortedNames.push_back(names[index]);
            }
            items.ReplaceAll(sorted);
            names = std::move(sortedNames);
        }
        state.shown = std::move(names);
        state.sorted = !wanted.empty();
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame; the sidebar may be between two lists.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
