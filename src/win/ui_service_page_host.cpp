// The host of the app pages (the Marketplace, an extension's page, Ampify's settings): a grid beside Apple Music's frame
// that shows while the route points to one of them, its header, and the Frame its pages come and go in.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include "../core/topbar.hpp"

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

constexpr xaml::Thickness kHostPadding{32, 16, 16, 16};
constexpr double kHeaderGap = 16;      // under the header
constexpr double kScrollBarRoom = 16;  // at the right of a page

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

}  // namespace

// Keeps the host clear of Apple Music's see-through play bar, which the frame runs under, above or below it.
void PlacePageHost(WindowContext& context, const xaml::XamlRoot& root) {
    if (!context.pageHost || !media::VisualTreeHelper::GetParent(context.pageHost)) return;
    std::optional<winrt::Windows::Foundation::Rect> frame = NamedBounds(context, "ContentFrame");
    if (!frame) return;
    ContentArea area = FindContentArea(context, root.Size().Height);
    // With the bar at the bottom, the pages run under the window's caption and the search strip (Cosy): the page's
    // header went under them. It starts below that strip, as Apple's pages do with their top spacer.
    double top = std::max(0.0, std::max(area.top, kTopbarHeight) - frame->Y);
    double bottom = area.height > 0 ? std::max(0.0, frame->Y + frame->Height - (area.top + area.height)) : 0.0;
    xaml::Thickness margin{0, top, 0, bottom};
    if (context.pageHost.Margin() != margin) context.pageHost.Margin(margin);
}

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
    return false;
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
    host.Padding(kHostPadding);
    controls::RowDefinition headerRow;
    headerRow.Height(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    controls::RowDefinition bodyRow;
    bodyRow.Height(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    host.RowDefinitions().Append(headerRow);
    host.RowDefinitions().Append(bodyRow);

    controls::StackPanel header;
    header.Orientation(controls::Orientation::Horizontal);
    header.Margin(xaml::Thickness{0, 0, 0, kHeaderGap});
    controls::TextBlock title = MakeText(L"", "title", false);
    title.FontWeight(winrt::Windows::UI::Text::FontWeight{600});  // as Apple's page titles (Settings, 28 or 34 px)
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    header.Children().Append(MakeBackButton(shared, owner));
    header.Children().Append(title);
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
    context.pageFrame = frame;
    context.pageTitle = title;
    shared.Once("page-host", "Interface: app page host made, beside Apple Music's frame");
    return true;
}

namespace {

// A page's body: its scroll and the slot of its content. Apple Music's style lets a ScrollViewer scroll sideways,
// which measured the page wider than the panel and cut its right column. The right margin keeps the content clear of
// the scroll bar, which Windows draws over it.
controls::ScrollViewer MakePageBody(WindowContext& context) {
    controls::ScrollViewer scroll;
    scroll.HorizontalScrollMode(controls::ScrollMode::Disabled);
    scroll.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
    controls::Border slot;
    slot.Margin(xaml::Thickness{0, 0, kScrollBarRoom, 0});
    scroll.Content(slot);
    QuietScrollBar(scroll);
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
        // Ampify's page opened from Settings' list is a subpage of Settings; from elsewhere, a page like the others.
        const bool subpage = entry->motion == PageMotion::Subpage && ShownSettingsList(context);
        view.leave = subpage ? PageMotion::Subpage : PageMotion::Page;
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
    shown.Content(MakePageBody(context));
    view.slot = context.pageSlot;
    return view;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
