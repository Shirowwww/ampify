// The host of the app pages (the Marketplace, an extension's page, Ampify's settings): a grid beside Apple Music's frame
// that shows while the route points to one of them, its header, and the Frame its pages come and go in.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include "../../core/ui/topbar.hpp"

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

namespace ampify::win::ui_service_detail {

// The frame of Apple Music's pages, from the last walk of the window.
controls::Frame ContentFrame(const WindowContext& context) {
    std::optional<int> index = uirender::FindByName(context.probe, "ContentFrame");
    if (!index || *index >= static_cast<int>(context.probeObjects.size())) return nullptr;
    return context.probeObjects[*index].get().try_as<controls::Frame>();
}

// The first element named `name` under `parent`, depth first, no deeper than `depth` levels.
xaml::DependencyObject FindNamedBelow(const xaml::DependencyObject& parent, std::wstring_view name, int depth) {
    if (depth <= 0) return nullptr;
    int32_t count = media::VisualTreeHelper::GetChildrenCount(parent);
    for (int32_t i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(parent, i);
        auto element = child.try_as<xaml::FrameworkElement>();
        if (element && element.Name() == name) return child;
        if (auto found = FindNamedBelow(child, name, depth - 1)) return found;
    }
    return nullptr;
}

namespace {

constexpr double kHostBottom = 16;     // under a page
constexpr double kScrollBarRoom = 16;  // at the right of a page
// Where Apple's Settings has its trail and its list (1.1792), from the top of the pages, and how far in its rows start:
// every page of the host stands there, read from Apple's Settings while it is under the host.
constexpr SettingsPlace kSettingsPlace{38, 22, 50, 26, 84, 10};
constexpr double kSettingsInset = 13;

// Puts the host in the grid of Apple Music's frame, in its cell and just above it: the app page lives in the layer of
// Apple's pages, under the sidebar's pane when it opens over them (a Popup drew over the pane). Put back if Apple
// Music takes it out.
bool AttachPageHost(WindowContext& context) {
    controls::Frame frame = ContentFrame(context);
    auto grid = frame ? media::VisualTreeHelper::GetParent(frame).try_as<controls::Panel>() : nullptr;
    if (!grid) return false;
    if (media::VisualTreeHelper::GetParent(context.pageHost) != grid) {
        RemoveFromParent(context.pageHost);
        std::uint32_t at = 0;
        grid.Children().IndexOf(frame, at);
        grid.Children().InsertAt(at + 1, context.pageHost);
    }
    controls::Grid::SetRow(context.pageHost, controls::Grid::GetRow(frame));
    controls::Grid::SetColumn(context.pageHost, controls::Grid::GetColumn(frame));
    controls::Grid::SetRowSpan(context.pageHost, controls::Grid::GetRowSpan(frame));
    controls::Grid::SetColumnSpan(context.pageHost, controls::Grid::GetColumnSpan(frame));
    // Apple's modal state moves the frame's z-index: the host follows it, so Apple's modal still covers both.
    int z = controls::Canvas::GetZIndex(frame);
    if (controls::Canvas::GetZIndex(context.pageHost) != z) controls::Canvas::SetZIndex(context.pageHost, z);
    return true;
}

// The header's row and the pages' edges, where Apple's Settings has its trail and its list: nothing moves when a page of
// the host takes Settings' place, or another page of the host the first one's.
void PlaceHeader(WindowContext& context, const SettingsPlace& place, double top, double bottom) {
    const xaml::Thickness padding{place.listX, std::max(0.0, place.trailY - top), std::max(0.0, place.listRight), bottom};
    const xaml::Thickness margin{std::max(0.0, place.trailX - place.listX), 0, 0, 0};
    // Least sizes, not fixed ones: with a larger Windows text size the trail grows past the sizes of 1.1792 (kSettingsPlace)
    // and was cut. Grown, it moves the page down a little rather than overlap it.
    const xaml::GridLength row{0, xaml::GridUnitType::Auto};
    const double rowHeight = place.listY - place.trailY;
    if (context.pageHost.Padding() != padding) context.pageHost.Padding(padding);
    if (context.pageHeader.Margin() != margin) context.pageHeader.Margin(margin);
    if (context.pageHeader.MinHeight() != place.trailHeight) context.pageHeader.MinHeight(place.trailHeight);
    controls::RowDefinition headerRow = context.pageHost.RowDefinitions().GetAt(0);
    if (headerRow.Height() != row) headerRow.Height(row);
    if (headerRow.MinHeight() != rowHeight) headerRow.MinHeight(rowHeight);
}

}  // namespace

// Keeps the host clear of Apple Music's see-through play bar, which the frame runs under, above or below it, and of a
// theme's bar at the foot that the pages run under.
void PlacePageHost(WindowContext& context, const xaml::XamlRoot& root) {
    if (!context.pageHost || !media::VisualTreeHelper::GetParent(context.pageHost)) return;
    std::optional<winrt::Windows::Foundation::Rect> frame = NamedBounds(context, "ContentFrame");
    if (!frame) return;
    ContentArea area = FindContentArea(context, root.Size().Height);
    // With the bar at the bottom, the pages run under the window's caption and the search strip (Cosy): the page's
    // header went under them. It starts below that strip, as Apple's pages do with their top spacer.
    double top = std::max(0.0, std::max(area.top, kTopbarHeight) - frame->Y);
    // The frame's foot in double, as FindContentArea adds it: a float sum rounds differently, and left a hair of room
    // under the pages of a window whose bar runs over none of them, which dropped the host's padding there.
    const double frameBottom = static_cast<double>(frame->Y) + frame->Height;
    double bottom = area.height > 0 ? std::max(0.0, frameBottom - (area.top + area.height)) : 0.0;
    std::optional<SettingsPlace> place = PlaceOfSettings(context);
    if (place) {
        top = std::min(top, place->trailY);
    } else if (!context.pageOverSettings) {
        place = kSettingsPlace;
        place->trailY += top;
        place->listY += top;
    }
    // Pages that run on under a bar at the foot (Cupertino's floating player): the host runs on with them to the foot,
    // and its page ends with room for the bar inside what scrolls instead, so its last row still scrolls clear of the
    // bar and no band of the window shows under it.
    const double room = bottom;
    const double hostBottom = room > 0 ? 0 : kHostBottom;
    if (place) {
        PlaceHeader(context, *place, top, hostBottom);
    } else if (xaml::Thickness padding = context.pageHost.Padding(); padding.Bottom != hostBottom) {
        padding.Bottom = hostBottom;  // Settings is being laid out: the header stays where it was
        context.pageHost.Padding(padding);
    }
    context.pageRoom = room;
    if (context.pageSlot) {
        xaml::Thickness slot = context.pageSlot.Margin();
        if (slot.Bottom != room) {
            slot.Bottom = room;
            context.pageSlot.Margin(slot);
        }
    }
    if (context.pageScroll) KeepScrollBarAbove(context.pageScroll, room);
    xaml::Thickness margin{0, top, 0, 0};
    if (context.pageHost.Margin() != margin) context.pageHost.Margin(margin);
}

namespace {

// Taken out of the header by hand: once the host has left the window, the trail reads no parent (RemoveFromParent) while
// the header still holds it, and the next page's title was drawn over it.
void DropTrail(WindowContext& context) {
    auto trail = std::exchange(context.pageTrail, nullptr);
    std::uint32_t index = 0;
    if (trail && context.pageHeader.Children().IndexOf(trail, index)) context.pageHeader.Children().RemoveAt(index);
    context.pagePath.clear();
}

}  // namespace

// True when the host is shown: not before Apple's frame is found, which the next refresh tries again.
bool ShowPageHost(WindowContext& context, bool visible, Selection selection) {
    if (!context.pageHost) return false;
    if (visible && !AttachPageHost(context)) return false;
    context.pageHost.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    if (visible) return true;
    UncoverApplePage(context, selection);
    RemoveFromParent(context.pageHost);  // Apple's grid holds only its own children while no app page shows
    // The page that showed goes with the host: the next one comes in over Apple Music's page (EnterPage).
    if (context.pageFrame) {
        context.pageFrame.Content(nullptr);
        context.pageFrame.BackStack().Clear();
    }
    context.pageSlot = nullptr;
    context.pageScroll = nullptr;
    DropTrail(context);
    return false;
}

namespace {

// The page an element registered for a route; nullptr once the element is off or uninstalled.
const Surface* PageOf(const WindowContext& context, const PageRoute& route) {
    for (const auto& [key, mounted] : context.surfaces) {
        const Surface& surface = mounted.surface;
        if (surface.kind == SurfaceKind::Page && surface.elementId == route.first && surface.id == route.second) {
            return &surface;
        }
    }
    return nullptr;
}

// The title of a page of the host.
winrt::hstring TitleOf(const WindowContext& context, const PageRoute& route) {
    if (route.second == kAmpifyPagePath) return kAmpifyPageTitle;
    const Surface* page = PageOf(context, route);
    return Wide(page && !page->title.empty() ? page->title : route.second);
}

constexpr std::size_t kToSettings = static_cast<std::size_t>(-1);  // PathStep::page of Apple's Settings

// The places the page on screen was opened from, then its own title: Apple's Settings when the visit began with
// Ampify's page there, then those TrailSteps names.
std::vector<PathStep> PathOf(const WindowContext& context) {
    std::vector<PathStep> path;
    if (!context.pageFrom.empty()) path.push_back({context.pageFrom, kToSettings});
    const auto& history = context.routeHistory;
    auto isThere = [&context](const PageRoute& route) { return PageIsThere(context, route); };
    for (std::size_t i : TrailSteps(history, *context.route, isThere)) path.push_back({TitleOf(context, history[i]), i});
    path.push_back({TitleOf(context, *context.route), history.size()});
    return path;
}

void GoBackTo(const WeakShared& weakShared, const std::shared_ptr<WindowContext>& context, std::size_t index) {
    if (index >= context->pagePath.size()) return;
    const std::size_t page = context->pagePath[index].page;
    if (page == kToSettings) {
        ClosePage(context);
    } else if (page < context->routeHistory.size()) {  // else the page on screen
        context->routeHistory.resize(page + 1);
        GoBackInPage(weakShared, context);
    }
}

}  // namespace

// Whether a route still leads to a page: Ampify's own always does.
bool PageIsThere(const WindowContext& context, const PageRoute& route) {
    return route.second == kAmpifyPagePath || PageOf(context, route) != nullptr;
}

// The header of the page on screen, as Apple's Settings has it: its title after the places it was opened from, whose
// names go back there ("Settings > Ampify", "Marketplace > Ampify"), and an arrow when the same app has a page to go
// back to. Called at each refresh: an app may change its title while its page shows.
void ShowHeader(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner) {
    WindowContext& context = *owner;
    if (!context.route || !context.pageHeader) return;
    const std::vector<std::size_t> steps =
        ReachableSteps(context.routeHistory, [&context](const PageRoute& route) { return PageIsThere(context, route); });
    const bool arrow = !steps.empty() && context.routeHistory[steps.back()].first == context.route->first;
    context.pageBack.Visibility(arrow ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    std::vector<PathStep> path = PathOf(context);
    if (context.pageTrail && context.pagePath == path) return;
    DropTrail(context);
    controls::BreadcrumbBar trail = MakeTrail(ShownAppleSettings(context), path);
    if (!trail) {
        shared.Once("page-header", "Interface: the header of the app pages could not be made");
        return;
    }
    trail.VerticalAlignment(xaml::VerticalAlignment::Top);
    controls::Grid::SetColumn(trail, 1);
    WeakShared weakShared = shared.weak_from_this();
    WeakContext weakContext = owner;
    trail.ItemClicked([weakShared, weakContext](controls::BreadcrumbBar const&,
                                                controls::BreadcrumbBarItemClickedEventArgs const& args) noexcept {
        try {
            if (auto live = weakContext.lock()) GoBackTo(weakShared, live, static_cast<std::size_t>(args.Index()));
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    context.pageHeader.Children().Append(trail);
    context.pageTrail = trail;
    context.pagePath = std::move(path);
}

namespace {

// WinUI's own back button, NavigationView's (its arrow and its states come with the style), else an arrow in a plain
// button; its name stays readable for screen readers and in the tooltip.
controls::Button MakeBackButton(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner) {
    controls::Button back;
    if (auto style = ThemeResource(L"NavigationBackButtonNormalStyle").try_as<xaml::Style>()) {
        back.Style(style);
    } else {
        controls::FontIcon arrow;
        arrow.Glyph(L"\xE72B");  // Back, in Segoe Fluent Icons
        arrow.FontSize(14);
        back.Content(arrow);
    }
    back.VerticalAlignment(xaml::VerticalAlignment::Center);
    back.Margin(xaml::Thickness{0, 0, 12, 0});
    controls::ToolTipService::SetToolTip(back, winrt::box_value(winrt::to_hstring(i18n::Text("page.back"))));
    Name(back, "AMPIFY_PageHost_back", i18n::Text("page.back"));
    // The handler holds the window context weakly, not the host: the host holds the button that holds the handler.
    WeakShared weakShared = shared.weak_from_this();
    WeakContext weakContext = owner;
    back.Click([weakShared, weakContext](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            if (auto live = weakContext.lock()) GoBackInPage(weakShared, live);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return back;
}

}  // namespace

// The host of an app page: a grid beside Apple Music's frame while the route points to the page (AttachPageHost).
// Apple Music's own frame is not replaced. Its header stays while the pages under it come and go in its Frame
// (EnterPage), as the trail of Apple's Settings stays over Settings' subpages.
bool EnsurePageHost(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner,
                    const xaml::DependencyObject& content) {
    WindowContext& context = *owner;
    if (context.pageHost) return true;
    auto rootElement = content.try_as<xaml::UIElement>();
    if (!rootElement || !rootElement.XamlRoot()) return false;
    controls::Grid host = LoadKitXaml(L"<Grid " + std::wstring(KitXmlns()) +
                                      L" Background='{ThemeResource SolidBackgroundFillColorBaseBrush}'/>")
                              .try_as<controls::Grid>();
    if (!host) host = controls::Grid();
    Name(host, "AMPIFY_PageHost", "App page");
    controls::RowDefinition headerRow;
    headerRow.Height(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    controls::RowDefinition bodyRow;
    bodyRow.Height(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    host.RowDefinitions().Append(headerRow);
    host.RowDefinitions().Append(bodyRow);

    controls::Grid header;
    header.VerticalAlignment(xaml::VerticalAlignment::Top);
    for (xaml::GridUnitType unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star}) {
        controls::ColumnDefinition column;
        column.Width(xaml::GridLength{1.0, unit});
        header.ColumnDefinitions().Append(column);
    }
    controls::Button back = MakeBackButton(shared, owner);
    header.Children().Append(back);
    host.Children().Append(header);

    // WinUI's navigation transitions play on the Pages of a Frame through its ContentTransitions, which the Frame's
    // default style leaves empty.
    controls::Frame frame;
    frame.Name(L"AMPIFY_PageFrame");
    controls::Grid::SetRow(frame, 1);
    media::Animation::TransitionCollection transitions;
    transitions.Append(media::Animation::NavigationThemeTransition());
    frame.ContentTransitions(transitions);
    host.Children().Append(frame);

    host.Visibility(xaml::Visibility::Collapsed);
    ClipSides(host);  // its pages slide in from 200 px past its right edge, over what stands there
    context.pageHost = host;
    context.pageHeader = header;
    context.pageBack = back;
    context.pageFrame = frame;
    shared.Once("page-host", "Interface: app page host made, beside Apple Music's frame");
    return true;
}

namespace {

// A page's body: its scroll and the slot of its content. Apple Music's style lets a ScrollViewer scroll sideways,
// which measured the page wider than the panel and cut its right column. The right margin keeps the content clear of
// the scroll bar, which Windows draws over it.
controls::ScrollViewer MakePageBody(const std::shared_ptr<WindowContext>& owner) {
    WindowContext& context = *owner;
    controls::ScrollViewer scroll;
    scroll.Name(L"AMPIFY_PageScroll");
    scroll.HorizontalScrollMode(controls::ScrollMode::Disabled);
    scroll.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
    controls::Border slot;
    slot.Margin(xaml::Thickness{context.pageInset, 0, std::max(kScrollBarRoom, context.pageInset), context.pageRoom});
    scroll.Content(slot);
    QuietScrollBar(scroll);
    // Its bar comes with its template, after the PlacePageHost of the refresh that made it: the room as it is then.
    WeakContext weakContext = owner;
    scroll.Loaded([weakContext](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            if (auto live = weakContext.lock()) KeepScrollBarAbove(sender.as<controls::ScrollViewer>(), live->pageRoom);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    context.pageScroll = scroll;
    context.pageSlot = slot;
    return scroll;
}

}  // namespace

// The slot of the page on screen. A new route's page (pageEntry) comes in a Page of its own that the host's Frame
// navigates to: with the transition of Apple Music's pages (PageMotion) over the Ampify page on screen, which leaves as
// WinUI has it, and with none over Apple Music's page, which SwapApplePage swaps it with. Called once the host shows,
// as a transition plays only in the live tree. Without a new route the page on screen stays, and a closed host has
// none. Each entry has a new slot, so a page shown again is rendered afresh.
PageView EnterPage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner) {
    WindowContext& context = *owner;
    namespace animation = media::Animation;
    std::optional<PageEntry> entry = std::exchange(context.pageEntry, std::nullopt);
    if (!entry && (context.pageSlot || context.pageClosed)) return {context.pageSlot, std::nullopt};
    PageView view;
    // Over Apple Music's page, which the Frame does not hold, the Frame plays nothing: SwapApplePage does it all.
    if (entry && !context.coveredFrame) {
        std::optional<AppleSettings> settings = ShownAppleSettings(context);
        context.pageOverSettings = settings.has_value();
        context.pageInset = settings ? SettingsInset(context, *settings) : kSettingsInset;
        // Ampify's page opened from Settings' list is a subpage of Settings; from elsewhere, a page like the others.
        const bool subpage = settings && context.routeHistory.empty() && entry->motion == PageMotion::Subpage;
        context.pageFrom = subpage ? SettingsName(*settings) : winrt::hstring();
        view.leave = context.pageFrom.empty() ? PageMotion::Page : PageMotion::Subpage;
    }
    animation::NavigationTransitionInfo info = animation::SuppressNavigationTransitionInfo();
    if (entry && !view.leave && entry->motion == PageMotion::Subpage) {
        animation::SlideNavigationTransitionInfo slide;
        slide.Effect(animation::SlideNavigationTransitionEffect::FromRight);
        info = slide;
    } else if (entry && !view.leave) {
        info = animation::EntranceNavigationTransitionInfo();
    }
    controls::Frame frame = context.pageFrame;
    const winrt::Windows::UI::Xaml::Interop::TypeName page = winrt::xaml_typename<controls::Page>();
    if (entry && entry->back) {
        // A Frame plays a transition backwards only on its way back: the page to go back to goes on its stack.
        frame.BackStack().Clear();
        frame.BackStack().Append(xaml::Navigation::PageStackEntry(page, nullptr, info));
        frame.GoBack(info);
    } else {
        frame.Navigate(page, nullptr, info);
    }
    frame.BackStack().Clear();
    frame.ForwardStack().Clear();
    auto shown = frame.Content().try_as<controls::Page>();
    if (!shown) {
        shared.journal.Write("Interface: the app page host could not open a page");
        return {};
    }
    // The host is see-through over the theme's panel: the Page paints nothing, whatever an app-wide style gives it.
    shown.Background(nullptr);
    shown.Content(MakePageBody(owner));
    view.slot = context.pageSlot;
    return view;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
