// The position of an element among its siblings (theme::kOrderProperty), read and written: an entry of Apple Music's
// sidebar, whose groups WinUI has to be helped with, or a child of a panel. Declared in xaml_backend_detail.hpp.

#if defined(AMPIFY_WITH_XAML)

#include "xaml_backend.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Windows.Foundation.Collections.h>

#include "../sidebar/sidebar_selection.hpp"
#include "../sidebar/user_order.hpp"
#include "tree_search.hpp"
#include "xaml_ending.hpp"
#include "xaml_backend_detail.hpp"

namespace ampify::win::xaml_detail {

namespace {

using Inspectables = winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable>;

using Groups = std::vector<controls::NavigationViewItem>;

// The entries of a list that are open, or closed.
void CollectGroups(const controls::NavigationView& navigation, const Inspectables& items, bool open, Groups& groups) {
    if (!items) return;
    for (const auto& entry : items) {
        auto group = ShownEntry(navigation, entry).try_as<controls::NavigationViewItem>();
        if (group && group.IsExpanded() == open) groups.push_back(group);
    }
}

// The sidebar's own groups (Library, Playlists): the open ones, or the closed ones.
Groups OuterGroups(const controls::NavigationView& navigation, bool open) noexcept {
    try {
        Groups groups;
        CollectGroups(navigation, navigation.MenuItems(), open, groups);
        CollectGroups(navigation, navigation.MenuItemsSource().try_as<Inspectables>(), open, groups);
        return groups;
    } catch (...) {
        return {};  // the sidebar left the window meanwhile
    }
}

// The groups inside `outer` (Library's pins): the open ones, or the closed ones.
Groups InnerGroups(const controls::NavigationView& navigation, const Groups& outer, bool open) noexcept {
    try {
        Groups groups;
        for (const auto& group : outer) {
            CollectGroups(navigation, group.MenuItems(), open, groups);
            CollectGroups(navigation, group.MenuItemsSource().try_as<Inspectables>(), open, groups);
        }
        return groups;
    } catch (...) {
        return {};
    }
}

void ExpandAll(const Groups& groups, bool open) {
    for (const auto& group : groups) {
        try {
            group.IsExpanded(open);
        } catch (...) {
            // The sidebar was built again meanwhile: the others still go on.
        }
    }
}

// The groups are closed and opened again after the moves of a pass. Interface thread only.
struct MoveRound {
    bool waiting = false;
    int turn = 0;  // a move ends the round under way: the next one takes over what it left closed
    std::set<std::string> toOpen;  // by name: Apple Music may build its sidebar again before they open
    winrt::Windows::Foundation::IInspectable selected;  // taken off by the first move, given back at the end
};

MoveRound& Round() {
    static auto& round = *new MoveRound();  // never destroyed: XAML is gone when the process ends
    return round;
}

// `step` after the layout, or now when the interface takes nothing more; not at all once another round took over.
template <typename Step>
void NextInRound(const controls::NavigationView& navigation, Step step) {
    auto next = [turn = Round().turn, step] {
        if (turn == Round().turn) step();
    };
    if (!TryEnqueueUi(navigation.DispatcherQueue(), winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                      next)) {
        next();
    }
}

void CloseForNow(const Groups& groups) {
    for (const auto& group : groups) {
        if (const std::string key = EntryKey(group); !key.empty()) Round().toOpen.insert(key);
    }
    ExpandAll(groups, false);
}

void OpenAgain(Groups groups) {
    std::erase_if(groups, [](const auto& group) { return !Round().toOpen.contains(EntryKey(group)); });
    ExpandAll(groups, true);
}

// The open groups inside `outer()`, closed and opened again, then `done`.
template <typename Outer, typename Step>
void RefillInnerGroups(const controls::NavigationView& navigation, Outer outer, Step done) {
    CloseForNow(InnerGroups(navigation, outer(), true));
    NextInRound(navigation, [navigation, outer, done] {
        OpenAgain(InnerGroups(navigation, outer(), false));
        NextInRound(navigation, [done] {
            Round().toOpen.clear();
            done();
        });
    });
}

// A group closed when the sidebar moved empties the open ones inside it as the user opens it, however long after:
// they are filled again then, once. Known by address alone, so the sidebar's own event does not keep its items.
void RefillClosedGroupsOnceOpened(const controls::NavigationView& navigation) {
    // Never destroyed: XAML is gone when the process ends. One sidebar, so a new move takes the place of the last.
    static auto& watch = *new controls::NavigationView::Expanding_revoker();
    auto closed = std::make_shared<std::set<void*>>();
    for (const auto& group : OuterGroups(navigation, false)) closed->insert(winrt::get_abi(group));
    using ExpandingArgs = controls::NavigationViewItemExpandingEventArgs;
    watch = navigation.Expanding(
        winrt::auto_revoke, [closed](controls::NavigationView const& sender, ExpandingArgs const& args) noexcept {
            try {
                auto group = args.ExpandingItemContainer().try_as<controls::NavigationViewItem>();
                if (!group || closed->erase(winrt::get_abi(group)) == 0) return;
                NextInRound(sender, [sender, group] {
                    RefillInnerGroups(sender, [group] { return Groups{group}; }, [] {});
                });
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
}

// The page selected before the moves, unless another was chosen meanwhile. WinUI finds it only once its group is
// filled, and opens the group that holds it: those the user had closed close again.
void GiveSelectionBack(const controls::NavigationView& navigation) noexcept {
    try {
        const auto selected = std::exchange(Round().selected, nullptr);
        if (!selected || navigation.SelectedItem()) return;
        const Groups closed = OuterGroups(navigation, false);
        const Groups closedInside = InnerGroups(navigation, OuterGroups(navigation, true), false);
        SelectWithoutNavigating(navigation, selected);
        ExpandAll(closedInside, false);
        ExpandAll(closed, false);
    } catch (...) {
        // The sidebar left the window meanwhile: there is no selection to give back.
    }
}

// WinUI makes a moved entry again as for the open pane, whose margins cut its icon in the folded one: the state it gives
// the entries as the pane folds is put on again.
void FoldEntriesAgain(const controls::NavigationView& navigation) noexcept {
    try {
        if (navigation.IsPaneOpen() || navigation.DisplayMode() == controls::NavigationViewDisplayMode::Minimal) return;
        for (const Inspectables& items : {navigation.MenuItems(), navigation.MenuItemsSource().try_as<Inspectables>()}) {
            if (!items) continue;
            for (const auto& entry : items) {
                const auto presenter = FindDepthFirstNamed<controls::Control>(ShownEntry(navigation, entry),
                                                                              L"NavigationViewItemPresenter", 3);
                if (!presenter) continue;
                xaml::VisualStateManager::GoToState(presenter, L"NotClosedCompactAndTopLevelItem", false);
                xaml::VisualStateManager::GoToState(presenter, L"ClosedCompactAndTopLevelItem", false);
            }
        }
    } catch (...) {
        // The sidebar left the window meanwhile.
    }
}

// WinUI shows a moved group open but without its entries until it is closed and opened again. Each step waits for the
// layout of the one before. Opening a group empties the ones inside it the same way: they go second, once it is open.
void RefillGroupsAfterMove(const controls::NavigationView& navigation) {
    ++Round().turn;
    if (Round().waiting) return;
    Round().waiting = TryEnqueueUi(
        navigation.DispatcherQueue(), winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [navigation] {
            Round().waiting = false;
            FoldEntriesAgain(navigation);
            CloseForNow(OuterGroups(navigation, true));
            NextInRound(navigation, [navigation] {
                OpenAgain(OuterGroups(navigation, false));
                NextInRound(navigation, [navigation] {
                    RefillInnerGroups(navigation, [navigation] { return OuterGroups(navigation, true); }, [navigation] {
                        GiveSelectionBack(navigation);
                        RefillClosedGroupsOnceOpened(navigation);
                        FoldEntriesAgain(navigation);
                    });
                });
            });
        });
    if (!Round().waiting) GiveSelectionBack(navigation);
}

// WinUI closes the groups as the pane folds, and opens them with it again from a mark it left on each one's item. A move
// gives a group another item, with no mark or another group's. The items marked before the moves are kept, by name, until
// the pane opens. Interface thread only.
struct FoldedMarks {
    controls::NavigationView navigation{nullptr};
    std::int64_t token = 0;
    std::map<std::string, controls::NavigationViewItem> items;
};

FoldedMarks& Marks() {
    static auto& marks = *new FoldedMarks();  // never destroyed: XAML is gone when the process ends
    return marks;
}

void ForgetFoldedMarks() {
    const FoldedMarks marks = std::exchange(Marks(), {});
    if (!marks.navigation) return;
    marks.navigation.UnregisterPropertyChangedCallback(controls::NavigationView::IsPaneOpenProperty(), marks.token);
}

// WinUI has just opened the marked items: each group takes the state of its own, whatever item shows it now.
void GiveFoldedGroupsBack(const controls::NavigationView& navigation) {
    Groups groups = OuterGroups(navigation, true);
    for (const auto& group : OuterGroups(navigation, false)) groups.push_back(group);
    std::vector<std::pair<controls::NavigationViewItem, bool>> wanted;  // read before any is written: items change hands
    for (const auto& group : groups) {
        const auto mark = Marks().items.find(EntryKey(group));
        if (mark != Marks().items.end()) wanted.emplace_back(group, mark->second.IsExpanded());
    }
    ForgetFoldedMarks();
    for (const auto& [group, open] : wanted) {
        if (group.IsExpanded() != open) group.IsExpanded(open);
    }
}

void KeepFoldedMarks(const controls::NavigationView& navigation) {
    if (navigation.IsPaneOpen()) return;
    if (Marks().navigation != navigation) {
        ForgetFoldedMarks();
        Marks().navigation = navigation;
        Marks().token = navigation.RegisterPropertyChangedCallback(
            controls::NavigationView::IsPaneOpenProperty(), [](xaml::DependencyObject const& sender, auto const&) noexcept {
                try {
                    auto opened = sender.as<controls::NavigationView>();
                    if (!opened.IsPaneOpen()) return;
                    TryEnqueueUi(opened.DispatcherQueue(), [opened] {
                        if (opened.IsPaneOpen()) GiveFoldedGroupsBack(opened);
                    });
                } catch (...) {
                    // A handler runs inside Apple Music's XAML frame: nothing may escape it.
                }
            });
    }
    for (const auto& group : OuterGroups(navigation, false)) {
        if (const std::string key = EntryKey(group); !key.empty()) Marks().items.try_emplace(key, group);
    }
}

// Reads where `item` sits in `items`, or moves it to `target` first. WinUI knows the page selected by its position: left
// in place, the selection went to the entry that came there. It is taken off for the move (GiveSelectionBack).
std::optional<std::uint32_t> MoveMenuItem(const controls::NavigationView& navigation, const Inspectables& items,
                                          const winrt::Windows::Foundation::IInspectable& item,
                                          std::optional<std::uint32_t> target) {
    std::uint32_t index = 0;
    if (!items || !item || !items.IndexOf(item, index)) return std::nullopt;
    if (!target || *target == index) return index;
    if (*target >= items.Size()) return std::nullopt;
    std::vector<std::string> keys;  // Apple's order, for "Apple's order" on the settings page
    for (const auto& entry : items) {
        if (std::string key = EntryKey(ShownEntry(navigation, entry)); !key.empty()) keys.push_back(key);
    }
    NoteSidebarOrder(keys);
    KeepFoldedMarks(navigation);
    if (auto selected = navigation.SelectedItem()) {
        Round().selected = selected;
        navigation.SelectedItem(nullptr);
    }
    items.RemoveAt(index);
    items.InsertAt(*target, item);
    // A source that does not tell the list it changed is given again, so the sidebar shows the new order.
    using Observed = winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable>;
    if (winrt::get_abi(items) == winrt::get_abi(navigation.MenuItemsSource().try_as<Inspectables>()) &&
        !items.try_as<Observed>()) {
        auto source = navigation.MenuItemsSource();
        navigation.MenuItemsSource(nullptr);
        navigation.MenuItemsSource(source);
    }
    RefillGroupsAfterMove(navigation);
    return *target;
}

}  // namespace

// The position of `object` in the list that holds it (theme::kOrderProperty): for a NavigationViewItem, the MenuItems
// of the nearest NavigationView, or its MenuItemsSource when the sidebar is filled from one (Apple Music's is); else
// the Children of its direct parent Panel (not an ItemsRepeater, which manages its own). With `target`, it moves there
// first. Nothing for footer items or a source that is not a list of objects.
std::optional<std::uint32_t> ItemPosition(const xaml::DependencyObject& object, std::optional<std::uint32_t> target) {
    if (object.try_as<controls::NavigationViewItemBase>()) {
        for (xaml::DependencyObject parent = media::VisualTreeHelper::GetParent(object); parent;
             parent = media::VisualTreeHelper::GetParent(parent)) {
            auto navigation = parent.try_as<controls::NavigationView>();
            if (!navigation) continue;
            if (auto shown = MoveMenuItem(navigation, navigation.MenuItems(), object, target)) return shown;
            auto source = navigation.MenuItemsSource().try_as<Inspectables>();
            return MoveMenuItem(navigation, source, navigation.MenuItemFromContainer(object.as<xaml::UIElement>()),
                                target);
        }
        return std::nullopt;
    }

    xaml::DependencyObject parent = media::VisualTreeHelper::GetParent(object);
    if (!parent) return std::nullopt;
    auto panel = parent.try_as<controls::Panel>();
    auto element = object.try_as<xaml::UIElement>();
    if (!panel || !element || parent.try_as<controls::ItemsRepeater>()) return std::nullopt;
    auto children = panel.Children();
    std::uint32_t index = 0;
    if (!children.IndexOf(element, index)) return std::nullopt;
    // A ::before or ::after image does not count: the theme's positions are among Apple Music's own children.
    std::vector<std::uint32_t> own;
    for (std::uint32_t i = 0; i < children.Size(); i++) {
        if (!IsDecor(children.GetAt(i))) own.push_back(i);
    }
    auto position = static_cast<std::uint32_t>(std::find(own.begin(), own.end(), index) - own.begin());
    if (!target) return position;
    if (*target >= own.size()) return std::nullopt;
    children.Move(index, own[*target]);
    return *target;
}

}  // namespace ampify::win::xaml_detail

#endif  // AMPIFY_WITH_XAML
