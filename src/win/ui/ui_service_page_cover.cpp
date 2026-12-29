// Apple Music's page under an app page: hidden while the app page covers it, with the sidebar's selection, and swapped
// with it as Apple Music's own pages are, on the way in and on the way back.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include "../sidebar/sidebar_selection.hpp"
#include "../xaml/xaml_ending.hpp"

#include <chrono>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

namespace ampify::win::ui_service_detail {

namespace {

// Building and laying out an Ampify page takes 100 to 200 ms: a page not drawn by then is shown without waiting more.
constexpr std::chrono::milliseconds kPageSwapWaitLimit{600};

}  // namespace

// Shows Apple Music's page again, and gives the host its own background back. Safe to call when nothing is covered.
// The sidebar's selection goes back as it was, unless Apple Music's navigation closed the page (it selects for itself)
// or the host only hides while the route changes (Keep: the next cover finds the selection already cleared).
void UncoverApplePage(WindowContext& context, Selection selection) noexcept {
    try {
        ++context.swapRun;  // a swap still running or waiting ends here (SwapApplePage, ClosePage), its pages put back
        motion::Settle(context.swap);
        if (auto frame = std::exchange(context.closingFrame, nullptr)) frame.Navigated(context.closingNavigated);
        if (context.pageHost) context.pageHost.IsHitTestVisible(true);
        if (context.pageHeader) context.pageHeader.Opacity(1);
        if (auto page = context.pageFrame ? context.pageFrame.Content().try_as<controls::Page>() : nullptr) {
            page.Opacity(1);
        }
        if (auto frame = std::exchange(context.coveredFrame, nullptr)) {
            frame.Navigated(context.coveredNavigated);
            frame.Navigating(context.coveredNavigating);
            frame.Opacity(context.coveredOpacity);
        }
        if (auto tint = std::exchange(context.coveredTint, nullptr)) tint.Visibility(xaml::Visibility::Visible);
        if (auto sidebar = std::exchange(context.coveredSidebar, nullptr)) {
            sidebar.ItemInvoked(context.coveredInvoked);
            sidebar.SelectionChanged(context.coveredSelected);
            if (auto pane = std::exchange(context.coveredPane, nullptr)) pane->Release();
            if (selection == Selection::GiveBack && context.coveredSelection && !sidebar.SelectedItem()) {
                SelectWithoutNavigating(sidebar, context.coveredSelection);
            }
        }
        if (selection != Selection::Keep) context.coveredSelection = nullptr;
        if (context.pageHost && context.pageBackground) context.pageHost.Background(context.pageBackground);
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
}

// Takes the watch of WatchSelectionBars off and lets the bars go. Interface thread only, as the bars are XAML.
void ForgetSelectionBars(WindowContext& context) noexcept {
    try {
        if (context.barsSidebar && context.barsToken) context.barsSidebar.SelectionChanged(context.barsToken);
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    context.barsSidebar = nullptr;
    context.barsToken = {};
    context.barsSelection = nullptr;
    context.hiddenBars.clear();
}

namespace {

constexpr int kPaneDepth = 12;          // the pane's grid sits 7 levels under the NavigationView
constexpr int kSelectionBarDepth = 26;  // and the bars 14 to 20 levels under that grid (1.1792, nested groups)

// The NavigationView puts out only the bar it lit itself: an item lit before its row was realized (the page Apple
// Music opens on, in the folded column) kept its bar once the selection was cleared. Every lit bar of the pane goes
// out here, kept with its opacity for WatchSelectionBars.
void HideSelectionBars(WindowContext& context, const xaml::DependencyObject& parent, int depth) {
    VisitDepthFirst(parent, depth, [&](const xaml::DependencyObject& child) {
        auto element = child.try_as<xaml::FrameworkElement>();
        if (!element || element.Name() != apple_ui::wide::kSelectionBar) return TreeStep::Into;
        if (element.Opacity() != 0) {
            context.hiddenBars.emplace_back(element, element.Opacity());
            element.Opacity(0);
        }
        return TreeStep::Past;
    });
}

// WinUI, which did not light those bars, does not light them again when their item comes back either: the next
// selection of the sidebar puts them back when it is the item they were lit for. Another item lights its own bar.
void WatchSelectionBars(const std::shared_ptr<WindowContext>& owner, const controls::NavigationView& sidebar) {
    if (owner->hiddenBars.empty() || owner->barsSidebar) return;
    WeakContext weakContext = owner;
    owner->barsSidebar = sidebar;
    owner->barsSelection = owner->coveredSelection;
    using ChangedArgs = controls::NavigationViewSelectionChangedEventArgs;
    owner->barsToken = sidebar.SelectionChanged(
        [weakContext](controls::NavigationView const& sender, ChangedArgs const&) noexcept {
            try {
                auto live = weakContext.lock();
                IInspectable selected = live ? sender.SelectedItem() : nullptr;
                if (!selected) return;  // Ampify's own clearing, or nothing selected yet
                if (selected == live->barsSelection) {
                    for (auto& [bar, opacity] : live->hiddenBars) bar.Opacity(opacity);
                }
                ForgetSelectionBars(*live);
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
}

// Apple Music lights the sidebar item of its page: while an app page shows, none of Apple's items is lit (Ampify's
// entry is), as on Apple's own Settings page. The item comes back when the app page closes (UncoverApplePage).
void ClearSidebarSelection(const std::shared_ptr<WindowContext>& owner, const controls::NavigationView& sidebar) {
    if (auto selected = sidebar.SelectedItem()) {
        owner->coveredSelection = selected;
        owner->coveredEntry = EntryKey(ShownEntry(sidebar, selected));
        sidebar.SelectedItem(nullptr);
    }
    if (auto pane = FindDepthFirstNamed(sidebar, apple_ui::wide::kSidebarColumn, kPaneDepth)) {
        HideSelectionBars(*owner, pane, kSelectionBarDepth);
        WatchSelectionBars(owner, sidebar);
    }
}

void PutOutCoveredEntry(const std::shared_ptr<WindowContext>& owner) {
    if (!owner->coveredSidebar || owner->coveredEntry.empty()) return;
    auto selected = owner->coveredSidebar.SelectedItem();
    if (!selected || EntryKey(ShownEntry(owner->coveredSidebar, selected)) != owner->coveredEntry) return;
    ClearSidebarSelection(owner, owner->coveredSidebar);
}

// Apple Music builds its sidebar again after a song that changed the library, and lights its page's entry: it stayed lit
// beside Ampify's until the next pass, for most of a second. It lights it as the pane opens too, which would fold the
// pane at once (PaneHold). Another entry is Apple Music on its way to that page, which closes the app page and keeps its
// own selection.
void WatchCoveredEntry(const std::shared_ptr<WindowContext>& owner, const controls::NavigationView& sidebar) {
    WeakContext weakContext = owner;
    owner->coveredPane = PaneHold::On(sidebar);
    using ChangedArgs = controls::NavigationViewSelectionChangedEventArgs;
    owner->coveredSelected = sidebar.SelectionChanged(
        [weakContext](controls::NavigationView const& sender, ChangedArgs const&) noexcept {
            try {
                auto selected = sender.SelectedItem();
                auto live = weakContext.lock();
                if (!selected || !live || !live->coveredPane) return;
                if (EntryKey(ShownEntry(sender, selected)) != live->coveredEntry) return;
                live->coveredPane->EntrySelected([weakContext] {
                    if (auto still = weakContext.lock()) PutOutCoveredEntry(still);
                });
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
}

// The Ampify page comes in over Apple Music's page, which no Frame of Ampify's holds, as WinUI's navigation would bring
// it in over a page of its own Frame: one Storyboard of WinUI's keyframes (motion::SwapPages), so the page that leaves,
// the header and the page that comes keep in step. Before a subpage, the list of Apple's Settings slides away under the
// trail, as before Settings' own subpages; before a page, Apple's whole page fades, as before Apple's Settings page. It
// begins at the first frame drawn after the new page loaded, as WinUI's own transitions wait for theirs: begun with the
// route, its clock ran through the 100 to 200 ms of building and laying out the Ampify page and it reached its end
// undrawn. The new page and the header wait hidden until then.
void StartPageSwap(const std::shared_ptr<WindowContext>& owner, PageMotion how, std::uint64_t run) {
    WindowContext& context = *owner;
    if (context.swapRun != run || !context.coveredFrame) return;  // cut short: UncoverApplePage put the page back
    auto page = context.pageFrame ? context.pageFrame.Content().try_as<controls::Page>() : nullptr;
    motion::PageSwapParts parts;
    parts.leaving = context.coveredFrame;
    parts.coming = page;
    parts.headerComing = context.pageHeader;
    if (how == PageMotion::Subpage) {
        if (std::optional<AppleSettings> settings = ShownAppleSettings(context)) {
            parts.leaving = settings->list;
            parts.headerLeaving = settings->trail;  // Ampify's, one step longer, takes its place at once
            parts.headersAtOnce = true;
        }
        parts.hidden = context.coveredFrame;  // the slide moves the list only; a page's fade hides the frame itself
    }
    if (context.pageHeader) context.pageHeader.Opacity(1);  // the Storyboard holds what comes later hidden
    if (page) page.Opacity(1);
    WeakContext weakContext = owner;
    motion::Navigation navigation = how == PageMotion::Subpage ? motion::Navigation::Subpage : motion::Navigation::Page;
    motion::Settle(context.swap);  // one swap at a time: one left running would keep its transforms on Apple's page
    context.swap = motion::SwapPages(parts, navigation, motion::Heading::Forward, [weakContext, run]() noexcept {
        try {
            auto live = weakContext.lock();
            if (!live || live->swapRun != run) return;
            // This runs in the Storyboard's own Completed: it stays alive until the handler returns.
            [[maybe_unused]] const auto story = live->swap.story;
            motion::Settle(live->swap);
            if (live->coveredFrame) live->coveredFrame.Opacity(0);  // after Settle, which lets go of the animated one
        } catch (...) {
            // Runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

// The opacity of a page that waits to come in. WinUI skips what is under an element at 0: a picture that opened during the
// wait stayed blank for as long as the page did. This much shows nothing, and is drawn (0.001 is skipped too).
constexpr double kUnseen = 0.004;

void SwapApplePage(const std::shared_ptr<WindowContext>& owner, PageMotion how) {
    WindowContext& context = *owner;
    std::uint64_t run = ++context.swapRun;
    auto page = context.pageFrame ? context.pageFrame.Content().try_as<controls::Page>() : nullptr;
    if (!page || page.IsLoaded()) {
        StartPageSwap(owner, how, run);
        return;
    }
    if (context.pageHeader) context.pageHeader.Opacity(kUnseen);
    page.Opacity(kUnseen);
    // The swap begins once, from the first frame drawn after the page loaded or, should that frame never come (a
    // window that stays minimised), from the timer: a page left hidden would still take the clicks over Apple's.
    struct Wait {
        bool begun = false;
        dispatching::DispatcherQueueTimer timer{nullptr};
    };
    auto wait = std::make_shared<Wait>();
    WeakContext weakContext = owner;
    auto begin = [weakContext, how, run, wait]() {
        if (wait->begun) return;
        wait->begun = true;
        if (wait->timer) wait->timer.Stop();
        wait->timer = nullptr;  // the timer's handler holds `wait`: let go of each other
        if (auto live = weakContext.lock()) StartPageSwap(live, how, run);
    };
    if (auto queue = page.DispatcherQueue()) {
        wait->timer = queue.CreateTimer();
        wait->timer.Interval(kPageSwapWaitLimit);
        wait->timer.IsRepeating(false);
        OnUiTick(wait->timer, [begin](auto&&, auto&&) { begin(); });
        wait->timer.Start();
    }
    auto token = std::make_shared<winrt::event_token>();
    *token = page.Loaded([begin, token](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            const auto start = begin;  // held here: removing the handler may let go of its captures
            if (auto loaded = sender.try_as<controls::Page>()) loaded.Loaded(*token);  // once
            // The first frame drawn after the page loaded: the work of building and laying it out is behind.
            auto rendered = std::make_shared<winrt::event_token>();
            *rendered = media::CompositionTarget::Rendered([start, rendered](
                                                               IInspectable const&, media::RenderedEventArgs const&) noexcept {
                try {
                    const auto once = start;
                    media::CompositionTarget::Rendered(*rendered);  // once
                    once();
                } catch (...) {
                    // A handler runs inside Apple Music's XAML frame: nothing may escape it.
                }
            });
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

// The way back to Apple Music's page, as a Frame's GoBack plays it: the app page leaves the way it came and Apple's
// comes back under it. False when there is nothing to play it from: no page covered, or the app page still waits to
// come in.
bool StartPageClose(const std::shared_ptr<WindowContext>& owner) {
    WindowContext& context = *owner;
    controls::Frame frame = context.coveredFrame;
    auto page = context.pageFrame ? context.pageFrame.Content().try_as<controls::Page>() : nullptr;
    if (!frame || !page || !page.IsLoaded() || (!context.swap.story && frame.Opacity() != 0)) return false;
    std::optional<AppleSettings> settings;
    if (!context.pageFrom.empty()) settings = ShownAppleSettings(context);
    UncoverApplePage(context);  // Apple's page is the one that shows from here on: its selection and its back with it
    context.pageHost.Background(media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()));
    context.pageHost.IsHitTestVisible(false);
    const std::uint64_t run = context.swapRun;
    WeakContext weakContext = owner;
    auto close = [weakContext, run]() noexcept {
        try {
            if (auto live = weakContext.lock(); live && live->swapRun == run) ShowPageHost(*live, false);
        } catch (...) {
            // Runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    // Apple Music goes to another page meanwhile: that page has its own way in, the app page is gone at once.
    context.closingFrame = frame;
    context.closingNavigated = frame.Navigated(
        [close](IInspectable const&, xaml::Navigation::NavigationEventArgs const&) noexcept { close(); });
    motion::PageSwapParts parts;
    parts.leaving = page;
    parts.hidden = page;
    parts.coming = settings ? settings->list : xaml::FrameworkElement(frame);
    parts.headerLeaving = context.pageHeader;
    parts.headersAtOnce = settings.has_value();  // Apple's trail is there already, under Ampify's
    context.swap = motion::SwapPages(parts, settings ? motion::Navigation::Subpage : motion::Navigation::Page,
                                     motion::Heading::Back, close);
    return true;
}

}  // namespace

// Closes the host on Apple Music's page under it.
void ClosePage(const std::shared_ptr<WindowContext>& context) {
    context->pageClosed = true;
    context->pageEntry.reset();
    if (!StartPageClose(context)) ShowPageHost(*context, false);
}

// The app page's own back: to the page shown before in this visit (a detail view of the Marketplace to its list), or,
// from the first page of the visit, the host closes on Apple Music's page under it. A page whose element was uninstalled
// or turned off since is passed over.
void GoBackInPage(const WeakShared& weakShared, const std::shared_ptr<WindowContext>& context) {
    const std::vector<std::size_t> steps = ReachableSteps(
        context->routeHistory, [&context](const PageRoute& route) { return PageIsThere(*context, route); });
    if (steps.empty()) {
        ClosePage(context);
        return;
    }
    context->routeHistory.resize(steps.back() + 1);
    context->backPending = true;
    QueueRefresh(weakShared, context);
}

namespace {

// Apple Music paints a panel behind its sidebar in the colour of the album or artist shown (a theme may spread it over
// the window). It goes with the page it belongs to: it stayed under the Marketplace, in the last artist's grey.
void HidePageTint(WindowContext& context) {
    std::optional<int> index = uirender::FindByName(context.probe, "SidebarTintPanel");
    if (!index || *index >= static_cast<int>(context.probeObjects.size())) return;
    auto tint = context.probeObjects[*index].get().try_as<xaml::UIElement>();
    if (!tint || tint.Visibility() != xaml::Visibility::Visible) return;
    tint.Visibility(xaml::Visibility::Collapsed);
    context.coveredTint = tint;
}

}  // namespace

// Hides Apple Music's page under the shown app page: the host turns see-through, so the app page sits on the theme's
// panel (its colour, acrylic, corners) as Apple Music's pages do. A navigation of Apple Music (sidebar, back arrow,
// search) closes the app page, as leaving a Spicetify app does.
void CoverApplePage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner,
                    std::optional<PageMotion> leaveAs) {
    WindowContext& context = *owner;
    controls::Frame frame = ContentFrame(context);
    if (!frame || !context.pageHost) return;
    if (frame == context.coveredFrame) {
        // Apple Music lights its page's entry again as it builds its sidebar again, after a song that changed the
        // library: put out once more, and the new entry is the one to give back.
        if (context.coveredSidebar && context.coveredSidebar.SelectedItem()) {
            ClearSidebarSelection(owner, context.coveredSidebar);
        }
        return;
    }
    UncoverApplePage(context, Selection::Keep);
    WeakContext weakContext = owner;
    WeakShared weakShared = shared.weak_from_this();
    // Apple's back (its arrow, the top bar's, the mouse's back button) would leave the page under the app page, a step
    // too far: it does what the app page's arrow does instead, so every back arrow agrees.
    using NavigatingArgs = xaml::Navigation::NavigatingCancelEventArgs;
    context.coveredNavigating = frame.Navigating([weakShared, weakContext](IInspectable const&,
                                                                            NavigatingArgs const& args) noexcept {
        try {
            auto live = weakContext.lock();
            if (!live || args.NavigationMode() != xaml::Navigation::NavigationMode::Back) return;
            args.Cancel(true);
            GoBackInPage(weakShared, live);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    auto leave = [weakContext]() noexcept {
        try {
            if (auto live = weakContext.lock()) {
                live->pageClosed = true;
                live->pageEntry.reset();
                ShowPageHost(*live, false, Selection::Drop);
            }
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    context.coveredNavigated = frame.Navigated(
        [leave](IInspectable const&, xaml::Navigation::NavigationEventArgs const&) noexcept { leave(); });
    if (std::optional<int> nav = uirender::FindByName(context.probe, apple_ui::kNavigation);
        nav && *nav < static_cast<int>(context.probeObjects.size())) {
        if (auto sidebar = context.probeObjects[*nav].get().try_as<controls::NavigationView>()) {
            // Cleared before Ampify listens: after a click on the item already selected, WinUI holds back an ItemInvoked
            // until the next change of selection. Taken for a way out, it closed the app page over Apple's hidden one.
            ClearSidebarSelection(owner, sidebar);
            // A folder of the sidebar that only opens or closes leaves the page where it is.
            using InvokedArgs = controls::NavigationViewItemInvokedEventArgs;
            context.coveredInvoked = sidebar.ItemInvoked([leave](IInspectable const&, InvokedArgs const& args) noexcept {
                try {
                    auto item = args.InvokedItemContainer().try_as<controls::NavigationViewItem>();
                    if (args.IsSettingsInvoked() || !item || item.SelectsOnInvoked()) leave();
                } catch (...) {
                    // A handler runs inside Apple Music's XAML frame: nothing may escape it.
                }
            });
            WatchCoveredEntry(owner, sidebar);
            context.coveredSidebar = sidebar;
        }
    }
    HidePageTint(context);
    context.coveredFrame = frame;
    context.coveredOpacity = frame.Opacity();
    if (leaveAs) {
        SwapApplePage(owner, *leaveAs);
    } else {
        frame.Opacity(0);
    }
    if (!context.pageBackground) context.pageBackground = context.pageHost.Background();
    context.pageHost.Background(media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()));  // still takes clicks
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
