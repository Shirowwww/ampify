// The popups (dialogs) and the fullscreen view, the app pages' content, and the mounting of every surface of the model in
// one window (ApplySurfaces). The host of the app pages: ui_service_page_host.cpp.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include "../theme/dialog_fonts.hpp"
#include "../apple/lcd_links.hpp"
#include "../sidebar/playlist_order.hpp"
#include "../../core/kit/whats_new.hpp"
#include "../../core/ui/topbar.hpp"

namespace ampify::win::ui_service_detail {

namespace {

// A page shown and laid out whose slot holds nothing, or a root of no height in a slot that has some.
bool DrawnEmpty(const MountedSurface& mounted, const controls::Border& slot) {
    if (!mounted.mounted || mounted.redrawnEmpty || mounted.slot != slot || !slot.IsLoaded()) return false;
    if (slot.Visibility() != xaml::Visibility::Visible || slot.ActualHeight() <= 0) return false;
    auto root = slot.Child().try_as<xaml::FrameworkElement>();
    return !root || root.ActualHeight() <= 0;
}

void MountPage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
               const xaml::DependencyObject& content, const Surface& surface) {
    bool routed = context->route && context->route->first == surface.elementId && context->route->second == surface.id;
    MountedSurface& mounted = context->surfaces[surface.key];
    if (!routed) {
        mounted.surface = surface;
        return;  // rendered when the extension navigates to it
    }
    if (!EnsurePageHost(shared, context, content)) return;
    if (context->pageEntry && !ShowPageHost(*context, true)) return;  // a transition plays only in the live tree
    PageView view = EnterPage(shared, context);
    controls::Border slot = view.slot;
    if (!slot) return;
    if (DrawnEmpty(mounted, slot)) {
        // Seen after a change of theme: the first visit showed an empty page, the second one drew it. Drawn again
        // from the model the element already gave, once per visit, so a page that is empty on purpose stays so.
        mounted.redrawnEmpty = true;
        mounted.mounted = false;
        shared.journal.Write("Interface: page \"" + SurfaceLabel(surface) + "\" was drawn empty, rendered again");
    }
    bool first = !mounted.mounted || mounted.slot != slot;
    if (first || mounted.surface.revision != surface.revision) {
        if (first) mounted.renderer.reset();
        mounted.slot = slot;
        uirender::PatchStats stats = RenderInto(shared, mounted, surface);
        mounted.mounted = true;
        JournalRender(shared, "page", surface, stats, first);
    }
    if (!context->pageClosed) ShowHeader(shared, context);
    // On every refresh: the host waits for Apple's frame, and goes back beside it if Apple Music took it out.
    if (!context->pageClosed && ShowPageHost(*context, true)) CoverApplePage(shared, context, view.leave);
}

// A part of the dialog's template (BackgroundElement, ContentScrollViewer), a few levels down; null before the template
// is applied.
xaml::FrameworkElement DialogPart(const xaml::DependencyObject& node, const wchar_t* name) {
    constexpr int kFrameDepth = 12;
    if (auto element = node.try_as<xaml::FrameworkElement>(); element && element.Name() == name) return element;
    return FindDepthFirstNamed(node, name, kFrameDepth);
}

// WinUI's template sets VerticalScrollBarVisibility="Disabled" on ContentScrollViewer (generic.xaml, ContentDialog):
// the content is then measured at the viewport's height and clipped, never scrolled. Auto measures it at its full
// height and scrolls what passes the frame's MaxHeight.
void LetDialogContentScroll(const controls::ContentDialog& dialog) {
    if (auto scroller = DialogPart(dialog, apple_ui::wide::kDialogScroller).try_as<controls::ScrollViewer>()) {
        scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    }
}

// A dialog as tall as the window reaches the title bar's strip, and one opened before Ampify's strip (the panel of
// what's new, at the start) lay under it, the strip's popup being opened later and so drawn above. Centred, the
// dialog keeps a strip's height clear at the top and the bottom.
void KeepDialogOffTopStrip(const controls::ContentDialog& dialog) {
    constexpr double kTemplateMaxHeight = 756;  // ContentDialogMaxHeight of WinUI's theme
    xaml::XamlRoot root = dialog.XamlRoot();
    xaml::FrameworkElement frame = DialogPart(dialog, L"BackgroundElement");
    if (!root || !frame) return;
    const double room = root.Size().Height - 2 * kTopbarHeight;
    if (room > 0) frame.MaxHeight(std::min(kTemplateMaxHeight, room));
}

// The dialog of a popup. Close, alone, stands for the default button: WinUI's accent button, as Ampify's other primary
// buttons. Its font, and that of the content's buttons: GiveDialogButtonsTextFont, once open (the style alone draws
// text in WebDings inside Apple Music).
controls::ContentDialog MakePopupDialog(UiService::Shared& shared, const Surface& surface,
                                        const xaml::FrameworkElement& root, const xaml::XamlRoot& xamlRoot) {
    controls::ContentDialog dialog;
    if (auto style = ThemeResource(L"DefaultContentDialogStyle").try_as<xaml::Style>()) dialog.Style(style);
    dialog.XamlRoot(xamlRoot);
    dialog.Title(winrt::box_value(Wide(surface.title.empty() ? surface.elementId : surface.title)));
    dialog.Content(root);
    dialog.CloseButtonText(Wide(i18n::Text("ui.close")));
    if (xaml::Style accent = AccentButtonStyle()) {
        dialog.CloseButtonStyle(accent);
    } else if (shared.probe.button) {
        dialog.CloseButtonStyle(shared.probe.button);
    }
    Name(dialog, uirender::DialogName(surface.elementId, surface.nodeId),
         surface.title.empty() ? surface.elementId : surface.title);
    dialog.Opened([](controls::ContentDialog const& sender, controls::ContentDialogOpenedEventArgs const&) noexcept {
        try {
            GiveDialogButtonsTextFont(sender);
            LetDialogContentScroll(sender);
            KeepDialogOffTopStrip(sender);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    // The window resized: the dialog's room with it.
    dialog.SizeChanged([](IInspectable const& sender, xaml::SizeChangedEventArgs const&) noexcept {
        try {
            if (auto shown = sender.try_as<controls::ContentDialog>()) KeepDialogOffTopStrip(shown);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return dialog;
}

// A named popup closed by the user leaves the element's model (entry "popupClose"), so rendering the same name opens
// it again; until the model drops it, `dismissed` keeps it shut. Unnamed ones ("#n") are new at each open.
void WatchPopupClose(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context, const Surface& surface,
                     const controls::ContentDialog& dialog) {
    WeakShared weakShared = shared.weak_from_this();
    WeakContext weakContext = context;
    std::string key = surface.key;
    std::optional<UiEvent> closedEvent;
    if (!surface.id.empty() && surface.id[0] != '#') {
        closedEvent = UiEvent{surface.elementId, 0, false, "{\"popup\":" + Json::Quote(surface.id) + "}", dispatch::kPopupClose};
    }
    dialog.Closed([weakShared, weakContext, key, closedEvent](controls::ContentDialog const& sender,
                                                              controls::ContentDialogClosedEventArgs const&) noexcept {
        try {
            auto live = weakContext.lock();
            if (!live) return;
            live->dialogOpen = false;
            auto found = live->surfaces.find(key);
            // Still this surface's dialog: the user closed it. One the model removed is gone from `surfaces` already.
            bool byUser = found != live->surfaces.end() && found->second.dialog == sender;
            if (SharedPtr owner = weakShared.lock(); byUser && closedEvent && owner && owner->sink) owner->sink(*closedEvent);
            if (byUser) {  // else a popup opened again under this name while the old dialog was on its way out
                found->second.dismissed = true;
                found->second.dialog = nullptr;
            }
            QueueRefresh(weakShared, live);  // the next popup, if one waits
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

// A ContentDialog is open over this window's content, Apple Music's own (signing in) or one of ours.
bool ShowsDialog(const xaml::XamlRoot& root) {
    for (const auto& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
        if (popup.Child().try_as<controls::ContentDialog>()) return true;
    }
    return false;
}

void MountPopup(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                const xaml::DependencyObject& content, const Surface& surface) {
    MountedSurface& mounted = context->surfaces[surface.key];
    if (mounted.dismissed) return;
    if (auto dialog = mounted.dialog) {
        if (mounted.surface.revision == surface.revision) return;
        if (!mounted.renderer) {  // a panel of Ampify's own (the changes, the first look): the same whatever its revision
            mounted.surface = surface;
            return;
        }
        uirender::PatchStats stats;
        bool replaced = false;
        xaml::FrameworkElement root = mounted.renderer->Render(uirender::BuildRenderTree(surface.tree, surface.nodeId),
                                                               shared.probe, stats, replaced);
        if (replaced) dialog.Content(root);
        GiveDialogButtonsTextFont(dialog);  // the buttons of new content too
        mounted.surface = surface;
        JournalRender(shared, "popup", surface, stats, false);
        return;
    }
    if (context->dialogOpen) return;  // one dialog at a time: the next one opens when this one closes
    auto rootElement = content.try_as<xaml::UIElement>();
    if (!rootElement || !rootElement.XamlRoot()) return;
    // Apple's full-screen player covers the main window: a popup opened meanwhile (Sing's, from its button there)
    // shows over the player.
    xaml::XamlRoot xamlRoot = rootElement.XamlRoot();
    if (context->role == WindowRole::Main) {
        if (xaml::UIElement player = ShownPlayerContent()) xamlRoot = player.XamlRoot();
    }
    if (ShowsDialog(xamlRoot)) return;  // made for nothing, it would be refused: tried again on the next refresh

    uirender::PatchStats stats;
    controls::ContentDialog dialog{nullptr};
    if (surface.elementId == kReleaseNotesOwner) {
        mounted.renderer = nullptr;
        dialog = MakeWhatsNewDialog(shared, ReleaseScreenOf(shared.kit),
                                    uirender::DialogName(surface.elementId, surface.nodeId), xamlRoot);
    } else if (surface.elementId == kWelcomeOwner) {
        mounted.renderer = nullptr;
        dialog = MakeWelcomeDialog(shared, uirender::DialogName(surface.elementId, surface.nodeId), xamlRoot);
    } else {
        mounted.renderer = std::make_unique<XamlRenderer>(surface.elementId, shared.sink, RemoteImages(shared.journal, shared.kit));
        bool replaced = false;
        xaml::FrameworkElement root = mounted.renderer->Render(uirender::BuildRenderTree(surface.tree, surface.nodeId),
                                                               shared.probe, stats, replaced);
        dialog = MakePopupDialog(shared, surface, root, xamlRoot);
    }
    WatchPopupClose(shared, context, surface, dialog);
    try {
        dialog.ShowAsync();
    } catch (...) {
        return;  // another ContentDialog of Apple Music is open: tried again on the next refresh
    }
    context->dialogOpen = true;
    mounted.dialog = dialog;
    mounted.surface = surface;
    JournalRender(shared, "popup", surface, stats, true);
}

}  // namespace

// A Popup of the window that covers all of its content, above Apple Music and the other overlays, with a Close button
// at the top right. Escape closes it too. It lives outside Apple Music's pages, so their navigation leaves it alone.

UiEvent FullscreenClosed(const std::string& elementId, const std::string& session) {
    return UiEvent{elementId, 0, false, "{\"session\":" + session + "}", dispatch::kFullscreenClose};
}

namespace {

// Covers the whole window: called at each refresh, and the root's SizeChanged queues one.
void PlaceFullscreen(WindowContext& context, const xaml::XamlRoot& root) {
    if (!context.fullscreenPopup || !context.fullscreenHost) return;
    auto size = root.Size();
    double width = std::max(1.0, static_cast<double>(size.Width));
    double height = std::max(1.0, static_cast<double>(size.Height));
    if (context.fullscreenHost.Width() != width) context.fullscreenHost.Width(width);
    if (context.fullscreenHost.Height() != height) context.fullscreenHost.Height(height);
}

// Hides the view and gives the focus back to what had it, so the view never keeps it once closed.
void HideFullscreen(WindowContext& context) {
    if (!context.fullscreenPopup || !context.fullscreenHost) return;
    context.fullscreenHost.Visibility(xaml::Visibility::Collapsed);
    if (context.fullscreenPopup.IsOpen()) context.fullscreenPopup.IsOpen(false);
    xaml::UIElement previous = std::exchange(context.focusBefore, nullptr);
    try {
        if (previous && previous.XamlRoot()) previous.Focus(xaml::FocusState::Programmatic);
    } catch (...) {
        // That element left the tree meanwhile: the focus stays where XAML puts it.
    }
}

void ShowFullscreen(WindowContext& context, const xaml::XamlRoot& root) {
    if (!context.fullscreenPopup || !context.fullscreenHost) return;
    if (context.fullscreenHost.Visibility() != xaml::Visibility::Visible) {
        context.fullscreenHost.Visibility(xaml::Visibility::Visible);
    }
    if (context.fullscreenPopup.IsOpen()) return;
    try {
        context.focusBefore = xaml::Input::FocusManager::GetFocusedElement(root).try_as<xaml::UIElement>();
    } catch (...) {
        context.focusBefore = nullptr;
    }
    context.fullscreenPopup.IsOpen(true);
    context.fullscreenRaisedAt = context.overlayOpens;
    // The focus inside the view, so Escape reaches it at once.
    if (context.fullscreenClose) context.fullscreenClose.Focus(xaml::FocusState::Programmatic);
}

// The user closed the view (Close button or Escape): hidden at once, the element told, and its controls released at
// the next refresh, outside this handler. The surface stays closed until the element opens a new one.
void DismissFullscreen(const WeakShared& weakShared, const WeakContext& weakContext) noexcept {
    try {
        std::shared_ptr<WindowContext> live = weakContext.lock();
        SharedPtr shared = weakShared.lock();
        if (!live || !shared) return;
        HideFullscreen(*live);
        auto found = live->surfaces.find(live->fullscreenKey);
        if (found == live->surfaces.end() || found->second.dismissed) return;
        found->second.dismissed = true;
        const Surface& surface = found->second.surface;
        if (shared->sink) shared->sink(FullscreenClosed(surface.elementId, surface.id));
        shared->journal.Write("Interface: fullscreen view \"" + SurfaceLabel(surface) + "\" closed by the user");
        QueueRefresh(weakShared, live);
    } catch (...) {
        // A handler runs inside Apple Music's XAML frame: nothing may escape it.
    }
}

constexpr double kFullscreenCloseBand = 64;  // the Close button's margin (16) and height (38), and a gap

controls::Button MakeFullscreenClose() {
    controls::Button close;
    controls::FontIcon glyph;
    glyph.Glyph(L"\xE711");  // Cancel
    glyph.FontSize(16);
    close.Content(glyph);
    // Top left: the window's own minimize, maximize and close buttons hold the top right corner.
    close.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    close.VerticalAlignment(xaml::VerticalAlignment::Top);
    close.Margin(xaml::Thickness{16, 16, 0, 0});
    close.Padding(xaml::Thickness{10, 10, 10, 10});
    controls::ToolTipService::SetToolTip(close, winrt::box_value(Wide(i18n::Text("ui.close"))));
    Name(close, "AMPIFY_FullscreenHost_close", i18n::Text("ui.close"));
    return close;
}

controls::Border EnsureFullscreenHost(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner,
                                      const xaml::DependencyObject& content) {
    WindowContext& context = *owner;
    auto rootElement = content.try_as<xaml::UIElement>();
    xaml::XamlRoot xamlRoot = rootElement ? rootElement.XamlRoot() : nullptr;
    if (!xamlRoot) return nullptr;
    if (context.fullscreenSlot) {
        PlaceFullscreen(context, xamlRoot);
        return context.fullscreenSlot;
    }
    // Opaque, so a view that does not fill the window never shows Apple Music through it.
    controls::Grid host = LoadKitXaml(L"<Grid " + std::wstring(KitXmlns()) +
                                      L" Background='{ThemeResource SolidBackgroundFillColorBaseBrush}'/>")
                              .try_as<controls::Grid>();
    if (!host) host = controls::Grid();
    Name(host, "AMPIFY_FullscreenHost", "Fullscreen view");
    controls::Border slot;
    Name(slot, "AMPIFY_FullscreenSlot");
    // The view starts under the Close button's band, so its first line is never drawn beneath the button.
    slot.Margin(xaml::Thickness{0, kFullscreenCloseBand, 0, 0});
    controls::Button close = MakeFullscreenClose();
    host.Children().Append(slot);
    host.Children().Append(close);
    host.Visibility(xaml::Visibility::Collapsed);

    primitives::Popup popup;
    popup.XamlRoot(xamlRoot);
    popup.Child(host);
    // The handlers hold the window context weakly, never the host that holds them.
    WeakShared weakShared = shared.weak_from_this();
    WeakContext weakContext = owner;
    close.Click([weakShared, weakContext](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        DismissFullscreen(weakShared, weakContext);
    });
    host.KeyDown([weakShared, weakContext](IInspectable const&, xaml::Input::KeyRoutedEventArgs const& args) noexcept {
        try {
            if (args.Key() != winrt::Windows::System::VirtualKey::Escape) return;
            args.Handled(true);
            DismissFullscreen(weakShared, weakContext);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    context.fullscreenPopup = popup;
    context.fullscreenHost = host;
    context.fullscreenSlot = slot;
    context.fullscreenClose = close;
    PlaceFullscreen(context, xamlRoot);
    shared.Once("fullscreen-host", "Interface: fullscreen host opened in a Popup of the window");
    return slot;
}

void MountFullscreen(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                     const xaml::DependencyObject& content, const Surface& surface) {
    MountedSurface& mounted = context->surfaces[surface.key];
    mounted.surface.kind = SurfaceKind::Fullscreen;  // so Unmount knows it before the first render
    mounted.surface.key = surface.key;
    if (mounted.dismissed) {
        // Closed by the user: its controls go now, outside the handler that closed it.
        if (mounted.renderer) {
            if (mounted.slot && mounted.slot.Child() == mounted.renderer->Root()) mounted.slot.Child(nullptr);
            mounted.renderer.reset();
        }
        return;
    }
    controls::Border slot = EnsureFullscreenHost(shared, context, content);
    if (!slot) return;
    bool first = !mounted.mounted || mounted.slot != slot;
    if (first || mounted.surface.revision != surface.revision) {
        if (first) mounted.renderer.reset();
        mounted.slot = slot;
        uirender::PatchStats stats = RenderInto(shared, mounted, surface);
        mounted.mounted = true;
        JournalRender(shared, "fullscreen view", surface, stats, first);
    }
    context->fullscreenKey = surface.key;
    auto element = content.try_as<xaml::UIElement>();
    if (element && element.XamlRoot()) ShowFullscreen(*context, element.XamlRoot());
}

void Unmount(WindowContext& context, MountedSurface& mounted) {
    try {
        if (mounted.surface.kind == SurfaceKind::Fullscreen) {
            if (auto slot = mounted.slot; slot && mounted.renderer && slot.Child() == mounted.renderer->Root()) {
                slot.Child(nullptr);
            }
            if (context.fullscreenKey == mounted.surface.key) {
                HideFullscreen(context);
                context.fullscreenKey.clear();
            }
        }
        if (auto dialog = mounted.dialog) dialog.Hide();
        if (mounted.surface.kind == SurfaceKind::Panel) SlidePanelOut(context, mounted.panelFrame);
        if (mounted.surface.kind == SurfaceKind::Page) {
            if (auto slot = mounted.slot; slot && slot == context.pageSlot && mounted.renderer &&
                                          slot.Child() == mounted.renderer->Root()) {
                slot.Child(nullptr);
                ShowPageHost(context, false);
            }
        }
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
}

constexpr std::size_t kMaxRouteHistory = 16;

// Keeps the page the host leaves in the history of the visit. A visit starts again after Apple Music's navigation
// closed the host, and a link to the page just left (the Marketplace's list after an uninstall) goes back instead, as
// does one to a page of another app already in the history, so the header never names a place twice: true then.
bool RememberRoute(WindowContext& context, const std::pair<std::string, std::string>& next) {
    auto& history = context.routeHistory;
    if (!context.route || context.pageClosed) {
        history.clear();
        return false;
    }
    if (*context.route == next) return false;
    auto earlier = std::find(history.rbegin(), history.rend(), next);
    if (earlier != history.rend() && (earlier == history.rbegin() || next.first != context.route->first)) {
        history.erase(std::prev(earlier.base()), history.end());
        return true;
    }
    history.push_back(*context.route);
    if (history.size() > kMaxRouteHistory) history.erase(history.begin());
    return false;
}

PageMotion MotionOf(const std::pair<std::string, std::string>& route) {
    return route.second == kAmpifyPagePath ? PageMotion::Subpage : PageMotion::Page;
}

// Ampify's settings page, in the host of the app pages while the route points to it.
void MountAmpifyPage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                     const xaml::DependencyObject& content) {
    if (!context->route || context->route->second != kAmpifyPagePath || context->pageClosed) return;
    if (!EnsurePageHost(shared, context, content)) return;
    if (context->pageEntry && !ShowPageHost(*context, true)) return;  // a transition plays only in the live tree
    PageView view = EnterPage(shared, context);
    if (!view.slot) return;
    if (!context->ampifyPage || context->ampifyPageStale) {
        context->ampifyPage = BuildAmpifyPage(shared);
        context->ampifyPageStale = false;
        shared.journal.Write("Settings: Ampify page built");
    }
    if (view.slot.Child() != context->ampifyPage) {
        RemoveFromParent(context->ampifyPage);  // still in the page that left
        view.slot.Child(context->ampifyPage);
    }
    ShowHeader(shared, context);
    if (ShowPageHost(*context, true)) CoverApplePage(shared, context, view.leave);
}

}  // namespace

void ApplySurfaces(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                   const xaml::DependencyObject& content) {
    std::vector<Surface> surfaces;
    std::optional<std::pair<std::string, std::string>> route;
    bool applePlayer = false;
    std::optional<GoToTarget> goTo;
    std::optional<std::uint64_t> playlist;
    bool playerCheck = false;
    uirender::PlayerMode playerMode;
    bool main = context->role == WindowRole::Main;
    bool closeToTray = false;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        surfaces = shared.surfaces;
        route = std::exchange(shared.pendingRoute, std::nullopt);
        applePlayer = main && std::exchange(shared.applePlayerPending, false);
        if (main) goTo = std::exchange(shared.goToPending, std::nullopt);
        if (main) playlist = std::exchange(shared.playlistPending, std::nullopt);
        playerCheck = main && std::exchange(shared.playerCheckPending, false);
        playerMode = shared.playerMode;
        closeToTray = shared.closeToTray;
    }
    if (main) FollowCloseRule(context->window.get(), closeToTray, shared.journal);
    if (applePlayer) OpenApplePlayer(context->window.get(), shared.journal, playerMode);
    else if (playerCheck) FollowApplePlayer(context->window.get(), shared.journal, playerMode);
    if (goTo) GoToPlaying(*goTo, shared.journal);
    if (playlist) shared.journal.Write(OpenPlaylistPage(*playlist) ? "Playlists: page opened" : "Playlists: not in the sidebar, page not opened");
    std::optional<std::pair<std::string, std::string>> left;  // the page on screen
    if (!context->pageClosed) left = context->route;
    bool back = false;
    if (route) {
        if (route->second == kAmpifyPagePath) route->first = kAmpifyPageOwner;  // one page, whoever opens it
        context->backPending = false;  // a navigation came after the click: it wins
        back = RememberRoute(*context, *route);
    } else if (std::exchange(context->backPending, false) && !context->routeHistory.empty()) {
        route = context->routeHistory.back();
        context->routeHistory.pop_back();
        back = true;
    }
    if (route) {
        if (context->closingFrame) ShowPageHost(*context, false);  // the page on its way out is gone at once
        context->route = route;
        context->pageClosed = false;
        if (route->second == kAmpifyPagePath) context->ampifyPageStale = true;  // what is installed may have changed
        if (left && *left == *route) {
            // The page on screen, asked for again: drawn again where it is, from its top.
            if (context->pageScroll) {
                context->pageScroll.ChangeView(nullptr, winrt::Windows::Foundation::IReference<double>(0.0), nullptr,
                                               true);
            }
        } else {
            // Back plays the way the page left came in, as a Frame's GoBack does.
            context->pageEntry = PageEntry{MotionOf(back && left ? *left : *route), back};
        }
        for (auto& [key, mounted] : context->surfaces) {
            if (mounted.surface.kind != SurfaceKind::Page) continue;
            mounted.surface.revision = 0;  // render again for the new route
            mounted.redrawnEmpty = false;
        }
    }

    std::set<std::string> present;
    for (const Surface& surface : surfaces) present.insert(surface.key);
    for (auto it = context->surfaces.begin(); it != context->surfaces.end();) {
        if (present.count(it->first)) {
            ++it;
            continue;
        }
        if (shared.goneReports++ < 5) {
            shared.journal.Write("Interface: \"" + it->first + "\" is no longer in the extension model, removed");
        }
        Unmount(*context, it->second);
        context->closedPanels.erase(it->first);
        it = context->surfaces.erase(it);
    }
    for (auto it = context->closedPanels.begin(); it != context->closedPanels.end();) {
        it = present.count(*it) ? std::next(it) : context->closedPanels.erase(it);  // the element stopped: shown again next time
    }

    for (const Surface& surface : surfaces) {
        try {
            switch (surface.kind) {
                case SurfaceKind::Panel: MountPanel(shared, context, content, surface); break;
                case SurfaceKind::Page: MountPage(shared, context, content, surface); break;
                case SurfaceKind::Popup: MountPopup(shared, context, content, surface); break;
                case SurfaceKind::Fullscreen: MountFullscreen(shared, context, content, surface); break;
                case SurfaceKind::Control: break;
            }
        } catch (const winrt::hresult_error& error) {
            shared.journal.Write("Interface: render of \"" + SurfaceLabel(surface) + "\" failed (" +
                                 HresultText(error.code().value) + ")");
        } catch (const std::exception& error) {
            shared.journal.Write("Interface: render of \"" + SurfaceLabel(surface) + "\" failed (" + error.what() + ")");
        }
    }
    try {
        MountAmpifyPage(shared, context, content);
    } catch (const winrt::hresult_error& error) {
        shared.journal.Write("Settings: the Ampify page failed (" + HresultText(error.code().value) + ")");
    }
    // A new route whose page did not come in this refresh: Apple Music's page shows until it does.
    if (context->pageEntry) ShowPageHost(*context, false, Selection::Keep);

    bool anyPanel = false;
    for (const auto& [key, mounted] : context->surfaces) {
        anyPanel = anyPanel || (mounted.surface.kind == SurfaceKind::Panel && mounted.panelFrame);
    }
    if (context->panelHost) context->panelHost.Visibility(anyPanel ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    // Mounting returns early when nothing changed: the overlays follow the window here, on every refresh. A Popup is
    // outside the window's tree, so it takes the light or dark mode of the window by hand (a light theme left the
    // panels dark).
    if (auto element = content.try_as<xaml::FrameworkElement>(); element && element.XamlRoot()) {
        if (context->panelPopup && context->panelHost) PlacePanelPopup(*context, element.XamlRoot());
        PlacePageHost(*context, element.XamlRoot());
        PlaceFullscreen(*context, element.XamlRoot());
        xaml::ElementTheme mode = element.ActualTheme();
        std::vector<xaml::FrameworkElement> overlays{context->panelHost, context->fullscreenHost};
        for (const auto& [key, mounted] : context->surfaces) overlays.push_back(mounted.dialog);
        for (const xaml::FrameworkElement& overlay : overlays) {
            if (overlay && overlay.RequestedTheme() != mode) overlay.RequestedTheme(mode);
        }
        // Another overlay opened after the fullscreen view: the view opens again, on top of it.
        if (context->fullscreenPopup && context->fullscreenPopup.IsOpen() &&
            context->fullscreenRaisedAt != context->overlayOpens) {
            context->fullscreenPopup.IsOpen(false);
            context->fullscreenPopup.IsOpen(true);
            context->fullscreenRaisedAt = context->overlayOpens;
            if (context->fullscreenClose) context->fullscreenClose.Focus(xaml::FocusState::Programmatic);
        }
    }

    try {
        PlaceControls(shared, context, surfaces);
    } catch (...) {
        shared.Once("controls-failed", "Interface: button placement failed");
    }
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
