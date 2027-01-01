#pragma once

// Internal to the interface service: the state of one window (WindowContext), the shared state of the service
// (UiService::Shared) and the functions its parts call in one another. Included by ui_service.cpp and the
// ui_service_*.cpp parts only. Each part includes this header first, so it compiles without the precompiled header
// (CI, with ccache).

#if defined(AMPIFY_WITH_XAML)

#include "ui_service.hpp"

#include <windows.h>
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <inspectable.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Provider.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Navigation.h>
#include <winrt/Windows.System.h>

#include "../../core/api/dispatch_names.hpp"
#include "../../core/ui/caption_clearance.hpp"
#include "../../core/extensions/element_settings.hpp"
#include "../../core/theme/look_changes.hpp"
#include "../../core/base/i18n.hpp"
#include "../../core/ui/page_history.hpp"
#include "../../core/ui/panel_radius.hpp"
#include "../../core/ui/sidebar_entry.hpp"
#include "../../core/base/json.hpp"
#include "../../core/base/settings.hpp"
#include "../../core/ui/song_room.hpp"
#include "../../core/ui_render/apple_tweaks.hpp"
#include "../../core/ui_render/mods.hpp"
#include "../../core/ui_render/probe.hpp"
#include "../../core/ui_render/render_tree.hpp"
#include "../../core/ui_render/surfaces.hpp"
#include "../../core/ui_render/svg_icon.hpp"
#include "../player/amp_item.hpp"
#include "../player/apple_player.hpp"
#include "../system/close_to_tray.hpp"
#include "../system/kit_command.hpp"
#include "../artwork/artwork_motion.hpp"
#include "../apple/mini_player_window.hpp"
#include "../sidebar/pane_hold.hpp"
#include "../theme/selection_pill.hpp"
#include "../../core/ui/apple_names.hpp"
#include "../../core/ui/own_names.hpp"
#include "../../core/kit/release_screen.hpp"
#include "ui_motion.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/xaml_host.hpp"
#include "../xaml/tree_search.hpp"

namespace ampify::win {

class OrderBoard;  // order_board.hpp

namespace ui_service_detail {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace primitives = xaml::Controls::Primitives;
namespace media = xaml::Media;
namespace automation = xaml::Automation;
namespace dispatching = winrt::Microsoft::UI::Dispatching;
using winrt::Windows::Foundation::IInspectable;
using uirender::ProbeNode;
using uirender::Surface;
using uirender::SurfaceKind;

// How a page of the host comes in, as Apple Music's pages do: Ampify's settings page as a subpage of Apple's Settings
// (SlideNavigationTransitionInfo, from the right), any other page as Apple's Settings page itself
// (EntranceNavigationTransitionInfo). WinUI plays them from one Ampify page to another, and Ampify plays their keyframes
// over Apple's page (SwapApplePage). Going back plays the way the page left came in, backwards.
enum class PageMotion { Subpage, Page };
struct PageEntry {
    PageMotion motion = PageMotion::Page;
    bool back = false;
};

// Apple's Settings while its list shows (ShownAppleSettings): the page of the list, the frame it slides in, and the
// trail over it.
struct AppleSettings {
    xaml::FrameworkElement list{nullptr};
    xaml::FrameworkElement detail{nullptr};
    controls::BreadcrumbBar trail{nullptr};
};
// Where the trail and that frame stand in Apple's frame of pages; `listRight` is the room right of the second.
struct SettingsPlace {
    double trailX = 0, trailY = 0, trailHeight = 0;
    double listX = 0, listY = 0, listRight = 0;
};
// A name in the header of an app page, and the page of the visit's history it goes back to (PathOf).
struct PathStep {
    winrt::hstring name;
    std::size_t page = 0;
    bool operator==(const PathStep&) const = default;
};
// An element cut at its left and right edges (ClipSides).
struct SideClip {
    winrt::weak_ref<xaml::FrameworkElement> element;
    media::RectangleGeometry clip{nullptr};
    winrt::event_token size{};
};
// The slot of the page on screen (EnterPage).
struct PageView {
    controls::Border slot{nullptr};
    std::optional<PageMotion> leave;  // came in over Apple Music's page, swapped with it this way (SwapApplePage)
};

// Ampify's own settings page, shown in the host of the app pages: the Ampify row of Settings and any app with ui.page
// (Ampify.ui.navigate) open it.
constexpr char kAmpifyPagePath[] = "/ampify/settings";
constexpr char kAmpifyPageOwner[] = "ampify";  // whichever element opened it
constexpr char kMarketplaceId[] = "marketplace";
constexpr wchar_t kAmpifyPageTitle[] = L"Ampify";

// Every menu and text field of that page has this width, so they line up and a longer choice never moves the row.
constexpr double kSettingControlWidth = 280;

inline winrt::hstring Wide(const std::string& text) {
    return winrt::to_hstring(text);
}

inline std::uintptr_t Identity(const IInspectable& object) {
    return reinterpret_cast<std::uintptr_t>(winrt::get_abi(object));
}

inline void Name(const xaml::FrameworkElement& element, const std::string& name, const std::string& accessible = {}) {
    element.Name(Wide(name));
    automation::AutomationProperties::SetAutomationId(element, Wide(name));
    if (!accessible.empty()) automation::AutomationProperties::SetName(element, Wide(accessible));
}

struct HostWatch {
    winrt::weak_ref<xaml::FrameworkElement> node;
    std::uintptr_t identity = 0;
    winrt::event_token loaded{};
    winrt::event_token unloaded{};
    xaml::DependencyProperty property{nullptr};
    std::int64_t propertyToken = 0;
};

struct MountedSurface {
    Surface surface;
    std::unique_ptr<XamlRenderer> renderer;
    // Everything Ampify makes is held strongly: in Apple Music a weak reference to a XAML object Ampify made never
    // resolves (the weak frame was gone every 5 s, then the weak slot right after it was made: an empty panel).
    // Released on the interface thread with the content (ReleaseContent).
    xaml::FrameworkElement panelFrame{nullptr};
    controls::Border slot{nullptr};  // holds the renderer's root
    xaml::UIElement filledRoot{nullptr};  // the root whose background the panel's card took (FillPanelFrame)
    controls::TextBlock title{nullptr};
    controls::ContentDialog dialog{nullptr};
    bool mounted = false;
    bool dismissed = false;  // a popup the user closed
    bool redrawnEmpty = false;  // a page found drawn empty was rendered again once for this route (DrawnEmpty)
};

struct PlacedControl {
    controls::Button button{nullptr};  // strong, like the panels: see MountedSurface (a sidebar entry is a Button too)
    bool reported = false;
    std::string label;     // shown now: a new one from setLabel replaces it in place
    bool hasIcon = false;  // the label is then the tooltip only
    bool active = false;   // on (Ampify.ui.setActive): drawn in the accent colour
    bool restain = false;  // the accent changed since it was drawn: drawn again at the next refresh
    bool disabled = false;  // greyed (Ampify.ui.setDisabled)
    bool inHeader = false;  // a sidebar entry standing in the sidebar's header (ampify.entry = header)
    // A sidebar entry in the list: the pane state it was laid out for, and its control, for a change of pane.
    bool laidOut = false;
    bool paneOpen = false;
    double iconShift = 0;
    UiControl entry;
    std::string elementId;  // with id, the button's place among Ampify's buttons
    int id = 0;
    std::string icon;       // for its entry in the "More" menu
    bool clickable = true;  // a text that only shows something never goes into the "More" menu
    bool folded = false;    // in the playback bar's "More" menu while the bar lacks room (FoldPlaybarButtons)
    double width = 0;       // its width when it was folded: the room it needs to come back
};

// A play bar button shown in Apple's full-screen player too (UiControl::player, FollowPlayerRow): a toggle with the
// style of the player's lyrics button, checked while the button is on. Strong, like the other buttons.
struct PlayerCopy {
    primitives::ToggleButton button{nullptr};
    std::string label;
    bool hasIcon = false;  // the label is then the tooltip only
    bool disabled = false;
};

// The compact mini player a theme asks for (--mini-window: compact, ui_service_mini_compact.cpp): what Ampify changed
// while Apple shows its compact view, given back when Apple shows more (a pane, the album view) or the theme lets go.
struct MiniCompactState {
    bool on = false;            // the window cut under the song's row, Apple's controls raised over it
    double band = 0;            // the caption band above the raised controls, where Ampify's buttons stand
    int appleClientHeight = 0;  // the client height Apple last gave its compact window, in physical pixels
    winrt::weak_ref<controls::Grid> controls;      // Apple's row of controls, the parent of Grid#TransportGrid
    winrt::weak_ref<xaml::FrameworkElement> view;  // MiniPlayerView#miniPlayerView, kept at the window's top
    winrt::Windows::Foundation::Numerics::float3 controlsTranslation{};  // the row's own Translation, put back
    controls::Border veil{nullptr};  // Ampify's acrylic under the raised controls, as see-through as they are
    std::optional<xaml::VerticalAlignment> viewAlignment;  // the view's own alignment, put back
};

// What Ampify holds of a window's content, dropped whole when that content goes: with its window, or when Apple Music
// gives the window another one (ReleaseContent). A part added here is released with the others, without a line there
// unless it must first be closed or taken out of Apple's tree.
struct WindowContent {
    std::vector<ProbeNode> probe;  // from the last discovery, with the objects below
    std::vector<winrt::weak_ref<xaml::DependencyObject>> probeObjects;
    std::map<std::string, MountedSurface> surfaces;
    std::map<std::string, PlacedControl> placed;
    // The Ampify row at the top of Settings, next to Apple's own (General, Playback...).
    winrt::weak_ref<xaml::FrameworkElement> entryPage;          // the page that has the row
    controls::Button settingsEntry{nullptr};                    // strong, like the panels: see MountedSurface
    // Holds the buttons of the playback bar folded for lack of room (FoldPlaybarButtons). Strong, like the buttons.
    controls::Button playbarMore{nullptr};
    // The panel Ampify puts in the sidebar's PaneFooter for the sidebar entries, and the footer Apple Music had there
    // (kept inside the panel, put back when the last entry goes). Strong, like the other hosts.
    controls::StackPanel sidebarHost{nullptr};
    xaml::UIElement sidebarOriginal{nullptr};
    // Strong, like the Popup: the panels stay ours even when Apple Music rebuilds the children of its page (in the
    // bench, a host added to MainPage's Grid went away within seconds and the panel was mounted again and again).
    controls::Grid panelHost{nullptr};
    bool panelDocked = false;  // the theme left the panels a column of their own (DockPanelPopup)
    controls::StackPanel panelStack{nullptr};
    // Strong: nothing else holds a Popup that is outside the tree, and its panels went with it (mounted again on every
    // refresh, never on screen). Released on the interface thread (ReleaseContent).
    primitives::Popup panelPopup{nullptr};
    controls::Grid pageHost{nullptr};  // app pages, beside Apple's frame; strong, like the panels: see MountedSurface
    // What stays while the pages change (ShowHeader): an arrow back to another page of the same app, and the trail.
    controls::Grid pageHeader{nullptr};
    controls::Button pageBack{nullptr};
    controls::BreadcrumbBar pageTrail{nullptr};
    // The pages under the header, each in a Page of its own that this Frame navigates to (EnterPage), with WinUI's
    // transitions from one Ampify page to another, as Apple Music's frames do, and with none over Apple's page, where
    // SwapApplePage plays them. Its body is the scroll of the page on screen and the slot within it.
    controls::Frame pageFrame{nullptr};
    controls::Border pageSlot{nullptr};
    controls::ScrollViewer pageScroll{nullptr};
    media::Brush pageBackground{nullptr};  // the host's own, when Apple Music's page cannot be hidden
    controls::Grid ampifyPage{nullptr};  // strong, like the hosts; built again each time it is opened
    // The pages the host's arrow goes back to, oldest first, within one visit: Apple Music's navigation ends it.
    std::vector<PageRoute> routeHistory;
    // The fullscreen view: a Popup of the window over all of its content, strong like the other hosts.
    primitives::Popup fullscreenPopup{nullptr};
    controls::Grid fullscreenHost{nullptr};
    controls::Border fullscreenSlot{nullptr};
    controls::Button fullscreenClose{nullptr};
    std::string fullscreenKey;                // the surface it shows, "" when none
    xaml::UIElement focusBefore{nullptr};     // what had the focus when it opened, focused again when it closes
};

// One XAML window of Apple Music (the main window or the mini player).
struct AudioBadgeState;  // ui_service_badge.cpp

struct WindowContext : WindowContent, std::enable_shared_from_this<WindowContext> {
    WindowRole role = WindowRole::Main;
    winrt::weak_ref<xaml::Window> window;
    dispatching::DispatcherQueue dispatcher{nullptr};
    uirender::RefreshTicket ticket;
    std::atomic<bool> discoverDirty{true};
    std::atomic<std::uint64_t> rootRevision{0};

    // Interface thread only, from here on.
    bool observed = false;
    std::optional<winrt::Windows::UI::Color> accentSeen;  // the accent text colour the lit buttons were drawn in
    winrt::weak_ref<xaml::DependencyObject> root;
    winrt::event_token rootLayout{};
    winrt::event_token rootSize{};
    bool rootLayoutActive = false;  // both handlers above are registered
    std::vector<HostWatch> watches;
    std::unordered_set<std::uintptr_t> watched;
    winrt::weak_ref<xaml::FrameworkElement> foundSettings;  // from the last discovery
    winrt::weak_ref<xaml::FrameworkElement> settingsPage;
    winrt::event_token settingsLayout{};
    bool settingsMounted = false;
    std::uint64_t settingsSeenMs = 0;
    winrt::weak_ref<xaml::FrameworkElement> foundMainSettings;  // from the last discovery
    winrt::weak_ref<xaml::FrameworkElement> foundSettingsRoot;  // Apple's SettingsPage, which holds the one above
    SideClip settingsClip;                                      // on that page (KeepSettingsOffSidebar)
    // The sidebar's back arrow, header logo and pane, followed while the sidebar is folded (FollowFoldedLogo).
    winrt::weak_ref<xaml::FrameworkElement> foldBack;
    winrt::weak_ref<xaml::FrameworkElement> foldLogo;
    winrt::weak_ref<xaml::FrameworkElement> foldPane;
    // The playback bar's song column and the toggles at its right (FollowSongRoom), and the song's own margin.
    winrt::weak_ref<xaml::FrameworkElement> songColumn;
    winrt::weak_ref<xaml::FrameworkElement> songToggles;
    SongMargin songMargin;                      // the layout's and Ampify's, told apart (song_room.hpp)
    bool songFitting = false;                   // Ampify moves the song's right side
    double togglesDrop = 0;                     // how much lower Ampify put the toggles (KeepTogglesClearOfCaption)
    double songShift = 0;                       // how far left Ampify moved the song (KeepSongClearOfToggles)
    double togglesOverhang = 0;                 // what the slot of the toggles lacks, given back by their margin
    double togglesMargin = 0;                   // the left margin Ampify wrote for it (ShowWholeToggles)
    SongLimit songLimit;                        // its maximum width, while Ampify keeps it clear of the transport
    double songLimitedFor = 0;                  // the song's width when Ampify limited it
    // What stands left of the toggles in the bar, kept clear of Ampify's buttons (FoldPlaybarButtons).
    winrt::weak_ref<xaml::FrameworkElement> songDisplay;
    winrt::weak_ref<xaml::FrameworkElement> transport;
    bool songRoomQueued = false;  // FollowSongRoom's update waits for the layout pass to end
    // A play bar button's stretch of the progress line (Ampify.ui.playbar.mark, FollowPlaybarMark): Ampify's layer in
    // the track of Apple's scrubber, the track it was put in, and the stretch it shows, as parts of the song.
    controls::Grid markLayer{nullptr};
    winrt::weak_ref<controls::Grid> markTrack;
    double markFrom = -1;
    double markTo = -1;
    // The readout under the pointer (Ampify.ui.playbar.readout and onHover, FollowPlaybarHover): Ampify's layer in the
    // same track, the scrubber whose pointer events it follows (and its two handlers, to take them off), the length
    // the line stands for (0: no readout), the elements told where the pointer is, and the timer that spaces out
    // what they are told.
    controls::Canvas hoverLayer{nullptr};
    primitives::Popup hoverLabel{nullptr};  // the time, in a Popup of the window: the scrubber clips its own layer
    winrt::weak_ref<xaml::FrameworkElement> hoverScrubber;
    IInspectable hoverMoved{nullptr};  // boxed PointerEventHandler: RemoveHandler takes back the same object
    IInspectable hoverLeft{nullptr};
    dispatching::DispatcherQueueTimer hoverTimer{nullptr};
    double hoverTotal = 0;
    std::vector<std::string> hoverListeners;
    double hoverPart = -1;      // where the pointer is now, -1 when it is off the line
    double hoverSentPart = -1;  // what the listeners were told last
    std::uint64_t hoverSerial = 0;
    // What Ampify changed in Apple's audio badge (Ampify.ui.playbar.audioBadge, FollowAudioBadge), to give it back.
    std::shared_ptr<AudioBadgeState> audioBadge;

    // Main window only.
    // While panels show, the pages make room for them on their right, as Spotify's side views do: the padding of the
    // grid around Apple's pages, and the padding it had before (PushPages). Strong, released with the context.
    controls::Grid pushedPages{nullptr};
    xaml::Thickness pagesPadding{};
    double pushedRight = -1;  // the right padding Ampify set, -1 when it set none
    // Meanwhile Apple's sidebar folds as it does for Apple's own right pane (FoldSidebarForRoom): its NavigationView,
    // the threshold Apple gave it, and the one Ampify set (-1 when none), to tell Apple's later writes from Ampify's.
    winrt::weak_ref<controls::NavigationView> roomSidebar;
    double sidebarThreshold = -1;
    double sidebarThresholdSet = -1;
    int panelHostsMade = 0;
    // What the header names (ShowHeader): the title of the page on screen after the places it was opened from
    // (`pagePath`). `pageFrom`: the name of Apple's Settings when the visit began with Ampify's page there, which then
    // begins the path. `pageOverSettings`: the visit began over Apple's Settings, and the header stands where Apple's
    // does. `pageInset`: how far in from their frame the pages start, as Settings' rows.
    std::vector<PathStep> pagePath;
    winrt::hstring pageFrom;
    bool pageOverSettings = false;
    double pageInset = 0;
    double pageRoom = 0;  // under a page that runs on under a bar at the foot, for the bar (PlacePageHost)
    std::optional<PageEntry> pageEntry;  // a new route's way in, until its page is first mounted
    // The swap of Apple Music's page for a new Ampify page (SwapApplePage) or back (ClosePage), and the count that tells
    // the end of the current swap from that of one cut short. On the way back Apple's frame is no longer covered, and
    // its navigation ends the swap.
    motion::PageSwap swap;
    std::uint64_t swapRun = 0;
    controls::Frame closingFrame{nullptr};
    winrt::event_token closingNavigated{};
    // While an app page shows, Apple Music's page under it is hidden, so the theme's panel shows through the host, and
    // Apple Music's navigation closes the app page. Strong until the app page closes (UncoverApplePage).
    controls::Frame coveredFrame{nullptr};
    double coveredOpacity = 1.0;
    xaml::UIElement coveredTint{nullptr};  // Apple's panel in the covered page's colour, hidden with it
    winrt::event_token coveredNavigated{};
    winrt::event_token coveredNavigating{};  // Apple's back, turned into the app page's own (GoBackInPage)
    controls::NavigationView coveredSidebar{nullptr};  // its item already selected does not navigate: watched too
    winrt::event_token coveredInvoked{};
    IInspectable coveredSelection{nullptr};  // Apple's sidebar item lit before the app page showed
    std::string coveredEntry;                // its name, and the watch that puts it out again (WatchCoveredEntry)
    winrt::event_token coveredSelected{};
    std::shared_ptr<PaneHold> coveredPane;   // keeps its pane open when Apple lights that entry
    // The sidebar's selection bars Ampify put out under an app page, with their opacity, until Apple's selection
    // changes again (WatchSelectionBars); strong, released on the interface thread (ForgetSelectionBars).
    std::vector<std::pair<xaml::FrameworkElement, double>> hiddenBars;
    IInspectable barsSelection{nullptr};
    controls::NavigationView barsSidebar{nullptr};
    winrt::event_token barsToken{};
    // Popups open in the order they were opened: when the panel or page popup opens after the fullscreen view, the
    // view is opened again so it stays on top.
    std::uint64_t overlayOpens = 0;
    std::uint64_t fullscreenRaisedAt = 0;
    // The NavigationView the entries follow: its pane opening, folding or changing mode lays them out again.
    winrt::weak_ref<controls::NavigationView> sidebarNavigation;
    std::int64_t sidebarPaneToken = 0;
    std::int64_t sidebarModeToken = 0;
    // The icon of Apple's first sidebar item (Apple's own, so weak resolves), and how far the entries' icons move to
    // sit on its axis (EntryIconShift), folded and open, each measured while the pane is in that state.
    winrt::weak_ref<xaml::FrameworkElement> sidebarAppleIcon;
    double sidebarIconShift = 0;
    double sidebarOpenIconShift = 0;
    // Apple's scrolling list of sidebar items, watched while folded, and the height each entry gives back to it
    // (FitFoldedList).
    winrt::weak_ref<controls::ScrollViewer> sidebarScroll;
    winrt::event_token sidebarScrollSize{};
    EntryCut sidebarEntryCut;
    bool foldedListQueued = false;  // FitFoldedList waits for the layout pass to end
    std::set<std::string> closedPanels;
    std::optional<PageRoute> route;
    bool pageClosed = false;
    bool backPending = false;          // the arrow was clicked with a page to go back to
    bool ampifyPageStale = true;
    bool dialogOpen = false;
    // The entries of the extensions for Apple Music's menus (ui.menu): "app" ones for its main menu, "context" ones
    // for the menu of an item. They go into a menu while it is open, after the click or the key that opened it
    // (AddMenuEntries); the timer looks a little longer for a menu that opens late.
    std::vector<UiControl> appEntries;
    std::vector<UiControl> contextEntries;
    winrt::weak_ref<xaml::UIElement> menuInput;          // the content whose clicks and keys are followed
    winrt::weak_ref<xaml::DependencyObject> menuSource;  // what the last click or key went to
    dispatching::DispatcherQueueTimer menuTimer{nullptr};
    int menuTries = 0;
    // The play bar buttons Apple's full-screen player shows too, by surface key, the panel of its row they stand in
    // (the lyrics button's), and the timer that looks again while the player's row is not laid out yet.
    std::map<std::string, PlayerCopy> playerCopies;
    HeldElement<controls::StackPanel> playerRow;  // the mini player's is Ampify's own
    dispatching::DispatcherQueueTimer playerRetry{nullptr};
    int playerTries = 0;

    // Main window only: the animated cover over the artwork of the play bar, of the full-screen player and of Ampify's
    // panels (Ampify.ui.animatedCover, FollowAnimatedCover), and the timer that looks again while the player is not laid out.
    std::shared_ptr<ArtworkMotionState> playbarMotion;
    std::shared_ptr<ArtworkMotionState> fullScreenMotion;
    std::shared_ptr<ArtworkMotionState> panelMotion;
    dispatching::DispatcherQueueTimer coverRetry{nullptr};
    int coverTries = 0;

    // Mini player only: what Ampify changed in its window, and the animated cover over its artwork
    // (Ampify.ui.miniPlayer.set or Ampify.ui.animatedCover, FollowMiniPlayer).
    MiniWindowState miniWindow;
    std::shared_ptr<ArtworkMotionState> miniMotion;
    // Ampify's buttons in the mini player's display, right of the song: the favourite star, then the players' buttons
    // of the extensions (the transport row has no room). Strong, like the other buttons; the state the star shows, and
    // until when a click's state stands while Apple applies it.
    controls::StackPanel miniHost{nullptr};
    primitives::ToggleButton miniStar{nullptr};
    std::optional<bool> miniStarShown;
    std::chrono::steady_clock::time_point miniStarHeld{};
    dispatching::DispatcherQueueTimer miniStarCheck{nullptr};
    MiniCompactState miniCompact;  // the compact mini player a theme asks for (ui_service_mini_compact.cpp)
};

// One element's settings card, held strongly: a weak reference to an element Ampify made never resolves. Its controls
// reach it through a std::weak_ptr, so they hold no cycle (UiService::Shared::settingsCards).
// The parts of a setting's row that change while it has no effect with the other settings as they are: its texts
// dimmed, its control off, and the line that says why (ui_service_settings_reach.cpp).
struct ReachParts {
    xaml::FrameworkElement texts{nullptr};
    xaml::FrameworkElement control{nullptr};
    controls::TextBlock reason{nullptr};
};

// What the sliders of a card have yet to write, by setting: each one waits for its hand to rest.
using PendingWrites = std::map<std::string, std::function<void()>>;

// What Undo puts back on a card. A single Reset turns into its own Undo, for its row may be far from the toolbar: `key`
// names it. Empty after a Reset all or an Import, undone beside their line.
struct SettingsUndo {
    std::string key;
    uirender::ElementValues before;
};

struct SettingsCard {
    controls::StackPanel panel{nullptr};
    controls::TextBlock status{nullptr};
    controls::Button undo{nullptr};  // in the toolbar, after a Reset all or an Import
    SettingsUndo undoable;           // what the last of them, or of the Resets, took out
    uirender::ModEntry mod;                          // the element as settings.txt held it at the last change
    std::map<std::string, controls::Button> resets;  // each setting's Reset, by key
    std::map<std::string, ReachParts> reach;         // each setting's row, by key
    std::map<std::string, xaml::FrameworkElement> rows;  // the same rows whole, for a button that leads to one
    // A Reset takes its setting out: a slider moved just before must not write its value over it. Shared, for the
    // slider's timer outlives the rows the reset replaces, and a new one with each filling of the card (FillSettings).
    std::shared_ptr<PendingWrites> pending = std::make_shared<PendingWrites>();
};

// One element's settings folded under its name on the Ampify page (a theme, a snippet, an extension): closed until
// opened, and open again after the page is built again when it was left open (UiService::Shared::openFolds).
struct SettingsFold {
    controls::Expander expander{nullptr};
    std::string key;                                 // "<kind>:<id>"
    std::vector<settings_panel::SettingText> texts;  // its name, then each of its settings, for the search
    xaml::FrameworkElement divider{nullptr};         // the line above it, null for the first of its row
};

// The tabs and the search of the Ampify page: each tab shows one pane, a pane holds groups (a heading and a card), a
// group holds rows. The search looks through every pane at once and shows what matches under each pane's name. Built
// with the page and owned by UiService::Shared::settingsNav; the controls reach it through a std::weak_ptr.
class LookTab;  // look_tab.hpp

struct SettingsNav {
    struct Row {
        xaml::FrameworkElement unit{nullptr};     // the row with the line above it
        xaml::FrameworkElement divider{nullptr};  // null for a card's first row
        settings_panel::SettingText text;         // empty label: a row shown only for its folds
        std::vector<SettingsFold> folds;
    };
    struct Group {
        xaml::FrameworkElement whole{nullptr};
        std::size_t pane = 0;
        std::vector<std::size_t> rows;
    };
    struct Pane {
        controls::StackPanel panel{nullptr};
        controls::StackPanel groups{nullptr};     // where its groups go when something stands beside them
        xaml::FrameworkElement aside{nullptr};    // what does, hidden while searching
        xaml::FrameworkElement heading{nullptr};  // shown while searching only: the tab says it otherwise
        controls::NavigationViewItem tab{nullptr};
    };
    std::vector<Row> rows;
    std::vector<Group> groups;
    std::vector<Pane> panes;
    std::shared_ptr<LookTab> look;                // the Look tab's scene and choices
    std::shared_ptr<OrderBoard> order;            // the board of the Order group, whose handlers hold it weakly
    std::map<std::string, std::size_t> rowOfKey;  // the row of each of Ampify's own settings, by settings.txt key
    controls::AutoSuggestBox search{nullptr};
    controls::NavigationView tabs{nullptr};
    std::shared_ptr<SelectionPill> pill;  // crosses the tabs between the old one and the new one
    controls::TextBlock none{nullptr};
    controls::StackPanel host{nullptr};
    controls::Frame frame{nullptr};       // the chosen tab's pane, in a Page of its own
    controls::StackPanel found{nullptr};  // every pane, one under the other, while searching
    std::size_t shownPane = std::numeric_limits<std::size_t>::max();  // the pane on screen, to animate a change only
    bool wasSearching = false;
    bool searching = false;  // the search is opening folds: their state is not remembered
};

// Saving everything to a file and putting it back (ui_service_backup.cpp). The words outlive the page, which is built
// again once everything was put back.
struct BackupWords {
    std::string line;      // what the last command did, or is doing
    std::string undoName;  // the backup made before a file was put back
    bool busy = false;
};
struct BackupRow {
    controls::Button save{nullptr};
    controls::Button restore{nullptr};
    controls::Button undo{nullptr};
    controls::TextBlock line{nullptr};
    controls::Grid result{nullptr};  // the line and Undo, under the row
};

using SharedPtr = std::shared_ptr<UiService::Shared>;
using WeakShared = std::weak_ptr<UiService::Shared>;
using WeakContext = std::weak_ptr<WindowContext>;

// The part of the window where Apple Music shows its pages, in the window's coordinates. A theme may move the play bar
// and the panels (to the bottom, as floating panels), so the frame of the pages comes first; the names the discovery
// found are the fallback (Apple Music 1.1792: Grid#TransportBar at the top, Grid#PaneRoot on the left).
struct ContentArea {
    double left = 0;
    double top = 56;
    double width = 0;   // 0: up to the right edge of the window
    double height = 0;  // 0: down to the bottom edge of the window
};

}  // namespace ui_service_detail

struct UiService::Shared : std::enable_shared_from_this<UiService::Shared> {
    Shared(Journal& journal, std::filesystem::path kit, UiEventSink sink, UiModel& model)
        : journal(journal), kit(std::move(kit)), sink(std::move(sink)), model(model) {}

    Journal& journal;
    std::filesystem::path kit;
    UiEventSink sink;
    UiModel& model;  // thread-safe; the Mods card opens the Marketplace page through it
    std::atomic<bool> running{false};

    std::mutex mutex;  // guards what follows, up to the interface-thread part
    std::vector<std::shared_ptr<ui_service_detail::WindowContext>> windows;
    std::vector<uirender::Surface> surfaces;
    std::optional<std::pair<std::string, std::string>> pendingRoute;
    bool applePlayerPending = false;  // Ampify.ui.applePlayer.open, run by the next refresh of the main window
    bool playerCheckPending = false;  // a window showed: the next refresh looks for Apple's own full-screen player
    uirender::PlayerMode playerMode = uirender::PlayerMode::Window;  // apple.fullscreen, read by the worker
    bool closeToTray = false;  // apple.close, read by the worker
    UiPlaybarHover playbarHover;  // the progress line's readout and listeners, read by the worker
    UiAudioBadge audioBadge;      // what Apple's audio badge says, read by the worker
    std::optional<MiniPlayerAction> miniPlayerPending;  // Ampify.ui.miniPlayer.open/close/toggle, run by the main window
    std::optional<GoToTarget> goToPending;  // Ampify.ui.goTo, run by the next refresh of the main window
    std::optional<std::uint64_t> playlistPending;  // Ampify.playlists.open, likewise
    UiMiniPlayer miniPlayer;  // what the elements ask of the mini player's window, read by the worker
    UiAnimatedCover animatedCover;  // the album's animated cover and where it plays, read by the worker
    std::atomic<bool> entryInHeader{false};  // ampify.entry, read on the interface thread (PlaceSidebarItem)
    std::string cardTheme;   // the theme the Ampify page shows
    bool cardStale = false;  // the theme changed elsewhere (Marketplace, ampify theme set): the card is built again

    // Interface thread only.
    int detachedReports = 0;  // log lines about panels taken out of their host, at most 5
    int goneReports = 0;      // log lines about surfaces gone from the model, at most 5
    StyleProbe probe;  // copied from the settings page once it was seen; WinUI defaults before
    // The settings cards of the Ampify page, which owns them: dropped when the page is built again, and a card out of
    // the page (its theme section rebuilt) when the next card is made.
    std::vector<std::shared_ptr<ui_service_detail::SettingsCard>> settingsCards;
    std::shared_ptr<ui_service_detail::SettingsNav> settingsNav;  // the page's tabs and search
    std::size_t settingsTab = 0;      // the tab shown, kept when the page is built again
    std::string settingsQuery;        // what the search holds, kept the same way
    theme::LookChanges lookChanges;   // of the Look tab, kept the same way
    ui_service_detail::BackupWords backup;
    ui_service_detail::BackupRow backupRow;  // the page's, null fields before it is built
    std::set<std::string> openFolds;  // the folds left open (SettingsFold::key)
    std::map<std::string, ui_service_detail::ReachParts> tweakReach;  // Ampify's own rows that may have no effect

    std::mutex onceMutex;
    std::set<std::string> logged;

    void Once(const std::string& key, const std::string& line) {
        {
            std::lock_guard<std::mutex> lock(onceMutex);
            if (!logged.insert(key).second) return;
        }
        journal.Write(line);
    }
};

namespace ui_service_detail {

// ui_service.cpp
ProbeNode Describe(const xaml::DependencyObject& node, int parent);
void RemoveFromParent(const xaml::FrameworkElement& element);
void QueueRefresh(const WeakShared& weakShared, const std::shared_ptr<WindowContext>& context) noexcept;
void Wake(const WeakShared& weakShared, const WeakContext& weakContext, std::uint64_t revision, bool discover) noexcept;

// ui_service_settings.cpp
controls::Grid BuildAmpifyPage(UiService::Shared& shared);
void WatchSettingsPage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);
void WatchSettingsEntry(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);

// ui_service_whats_new.cpp
// The changes since the release the person ran before, from the changelog built in (core/kit/whats_new.hpp).
std::string_view ReleaseNotesOf(const std::filesystem::path& kit);
// The highlights of this release and of those the person skipped: the ones tried from the Ampify folder, else those
// built in.
ReleaseScreen ReleaseScreenOf(const std::filesystem::path& kit);
// ui_service_welcome.cpp: the choice of a look at the first start.
controls::ContentDialog MakeWelcomeDialog(UiService::Shared& shared, const std::string& name, const xaml::XamlRoot& window);
controls::ContentDialog MakeWhatsNewDialog(UiService::Shared& shared, ReleaseScreen screen, const std::string& name,
                                           const xaml::XamlRoot& window);

// ui_service_mods.cpp
void OpenKitFolder(const std::filesystem::path& kit);

// Export and import of one element's settings, as a file and through the clipboard (ui_service_settings_io.cpp).
// `say` shows a short line under the card; `refresh` builds the card again from settings.txt, then shows its line.
using SettingsSay = std::function<void(const std::string&)>;
using SettingsRefresh = std::function<void(const std::string& notice, SettingsUndo undoable)>;
void ExportElementSettings(UiService::Shared& shared, const uirender::ModEntry& mod, const SettingsSay& say);
void ImportElementSettings(UiService::Shared& shared, const uirender::ModEntry& mod, const SettingsRefresh& refresh,
                           const SettingsSay& say);
xaml::FrameworkElement ModRow(UiService::Shared& shared, const uirender::ModEntry& mod);
xaml::FrameworkElement ModSettings(UiService::Shared& shared, const uirender::ModEntry& mod);
// The label and description of each of an element's settings, in the language the page shows.
std::vector<settings_panel::SettingText> ElementSettingTexts(const uirender::ModEntry& mod);
settings_panel::SettingText ShownSettingText(const uirender::ModEntry& mod, const SettingSpec& spec);
// A choice's option as the page shows it, in the element's translation when it has one.
std::string ShownOptionText(const uirender::ModEntry& mod, const std::string& option);

// ui_service_settings_reach.cpp: the settings that have no effect with the others as they are, greyed out with the
// reason (theme::ReadSettingReach), and the buttons that lead to a setting's one home on the page.
void RefreshReach(UiService::Shared& shared);
controls::Button GoToSetting(UiService::Shared& shared, const std::string& key);
void RevealSetting(UiService::Shared& shared, const std::string& key);

// ui_service_shortcut.cpp: the button of a shortcut setting. A click makes it listen, the next keys are given to `write`
// unless `takenBy` names what has them already.
controls::Button ShortcutButton(UiService::Shared& shared, const std::string& label, const std::string& value,
                                std::function<std::string(const std::string&)> takenBy,
                                std::function<void(const std::string&)> write);

// ui_service_settings_nav.cpp: the tabs, the search and the folds of the Ampify page (SettingsNav).
controls::StackPanel AddSettingsPane(UiService::Shared& shared, SettingsNav& nav, const std::string& tabKey);
controls::StackPanel AddSettingsGroup(UiService::Shared& shared, SettingsNav& nav, const std::string& name,
                                      const std::string& titleKey, const std::string& subtitleKey);
std::size_t AddSettingsRow(SettingsNav& nav, const controls::StackPanel& rows, const xaml::FrameworkElement& row,
                           settings_panel::SettingText text);
controls::Expander AddSettingsFold(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, std::size_t row,
                                   const uirender::ModEntry& mod, bool named, const std::string& title = {});
xaml::FrameworkElement SettingsNavBar(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav);
xaml::FrameworkElement SettingsPanes(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav);

// ui_service_settings.cpp: a row of the Ampify page, label and help on the left, the control on the right.
controls::Grid SettingsLabelledRow(UiService::Shared& shared, const std::string& label, const std::string& help,
                                   const xaml::FrameworkElement& control);
// One of Ampify's own choices as a row with a menu, found by its key.
void AddTweakRow(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows,
                 const uirender::TweakChoice& choice);
// The "New" mark of a setting that came after the release run before the update (core/kit/whats_new.hpp), or null, and
// what takes it away once the setting was looked at.
controls::Border NewMark(UiService::Shared& shared, const std::string& key);
std::function<void()> SeenOnce(UiService::Shared& shared, const controls::Border& mark, const std::string& key);
void OpenMarketplace(UiService::Shared& shared);

// ui_service_settings_look.cpp: the Look tab, and the button without a look of its own that its choices are.
void AddLookPane(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav);
controls::Button PlainButton();

// The caption under a row's help that says why it has no effect now; collapsed until then.
controls::TextBlock ReachLine(UiService::Shared& shared);
// ui_service_backup.cpp
void AddBackupRow(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows);
// ui_service_order.cpp: the Order group, a small Apple Music whose entries and buttons are dragged to their places.
void AddOrderGroup(UiService::Shared& shared, SettingsNav& nav);
void ShowSettingsState(UiService::Shared& shared, SettingsNav& nav, bool animate);

// ui_service_panels.cpp
void QuietScrollBar(const controls::ScrollViewer& scroll);
void KeepScrollBarAbove(const controls::ScrollViewer& scroll, double room);
ContentArea FindContentArea(const WindowContext& context, double windowHeight);
std::optional<winrt::Windows::Foundation::Rect> NamedBounds(const WindowContext& context, std::string_view name);
void OpenOverlay(WindowContext& context, const primitives::Popup& popup);
void ReleasePages(WindowContext& context);
void PlacePanelPopup(WindowContext& context, const xaml::XamlRoot& root);
std::string SurfaceLabel(const Surface& surface);
uirender::PatchStats RenderInto(UiService::Shared& shared, MountedSurface& mounted, const Surface& surface);
void JournalRender(UiService::Shared& shared, const char* what, const Surface& surface, const uirender::PatchStats& stats,
                   bool first);
void SlidePanelOut(WindowContext& context, const xaml::FrameworkElement& frame);
void MountPanel(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                const xaml::DependencyObject& content, const Surface& surface);

// ui_service_apple_settings.cpp
std::optional<AppleSettings> ShownAppleSettings(const WindowContext& context);
winrt::hstring SettingsName(const AppleSettings& settings);
controls::BreadcrumbBar MakeTrail(const std::optional<AppleSettings>& settings, const std::vector<PathStep>& path);
std::optional<SettingsPlace> PlaceOfSettings(const WindowContext& context);
double SettingsInset(const WindowContext& context, const AppleSettings& settings);
SideClip ClipSides(const xaml::FrameworkElement& element);
void KeepSettingsOffSidebar(WindowContext& context);
void ReleaseSettingsClip(WindowContext& context) noexcept;

// ui_service_page_cover.cpp
// What the sidebar's selection does when the app page stops covering Apple's.
enum class Selection { GiveBack, Drop, Keep };
void UncoverApplePage(WindowContext& context, Selection selection = Selection::GiveBack) noexcept;
void ForgetSelectionBars(WindowContext& context) noexcept;
void CoverApplePage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner,
                    std::optional<PageMotion> leaveAs = std::nullopt);
void ClosePage(const std::shared_ptr<WindowContext>& context);
void GoBackInPage(const WeakShared& weakShared, const std::shared_ptr<WindowContext>& context);

// ui_service_page_host.cpp
controls::Frame ContentFrame(const WindowContext& context);
bool EnsurePageHost(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner,
                    const xaml::DependencyObject& content);
bool ShowPageHost(WindowContext& context, bool visible, Selection selection = Selection::GiveBack);
void PlacePageHost(WindowContext& context, const xaml::XamlRoot& root);
bool PageIsThere(const WindowContext& context, const PageRoute& route);
void ShowHeader(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner);
PageView EnterPage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& owner);

// ui_service_pages.cpp
UiEvent FullscreenClosed(const std::string& elementId, const std::string& session);
void ApplySurfaces(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                   const xaml::DependencyObject& content);

// ui_service_sidebar.cpp
xaml::FrameworkElement SidebarIcon(const UiControl& control, bool active);
void ReleaseSidebarHost(WindowContext& context);
void PlaceSidebarItem(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context, PlacedControl& placed,
                      const UiControl& control);
void FollowFoldedLogo(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);

// ui_service_menus.cpp
void FollowMenus(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);

// ui_service_playbar.cpp
std::uint32_t StableIndex(const std::map<std::string, PlacedControl>& placed, const controls::StackPanel& parent,
                          std::optional<std::uint32_t> anchor, const std::string& elementId, int id);
void PlaceControls(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                   const std::vector<Surface>& surfaces);
void FollowSongRoom(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);

// ui_service_mark.cpp
void FollowPlaybarMark(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                       const std::vector<Surface>& surfaces);
void ReleasePlaybarMark(WindowContext& context) noexcept;
void FollowPlaybarHover(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);
void ReleasePlaybarHover(WindowContext& context) noexcept;

// ui_service_badge.cpp
void FollowAudioBadge(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);
void ReleaseAudioBadge(WindowContext& context) noexcept;

// ui_service_player.cpp
void FollowPlayerRow(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context,
                     const std::vector<Surface>& surfaces);
void ReleasePlayerRow(WindowContext& context) noexcept;
// The content of Apple's full-screen player while it is on screen and run by this thread, else null: a popup opened
// meanwhile shows over it, not behind it in the main window.
xaml::UIElement ShownPlayerContent() noexcept;
// The album's animated cover over the artwork of the play bar, of the full-screen player and of Ampify's panels
// (Ampify.ui.animatedCover), at each refresh of the main window; the mini player's is FollowMiniPlayer's.
void FollowAnimatedCover(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);
void ReleaseAnimatedCover(WindowContext& context) noexcept;
// The lyrics button of a player's transport row, whose style Ampify's buttons there take; null before it is laid out.
primitives::ToggleButton PlayerLyricsButton(const xaml::UIElement& content);
// A toggle whose state belongs to its owner: a click, a key or a screen reader's Toggle (which raises no Click) calls
// `changed` with the state asked for, and the toggle stays as the owner last showed it (ShowToggleState) until the
// owner shows the new one. Interface thread.
void OnPersonToggle(const primitives::ToggleButton& button, std::function<void(bool)> changed);
void ShowToggleState(const primitives::ToggleButton& button, bool on);

// ui_service_mini.cpp: Apple's mini player, on its own thread (its badge, the players' buttons, its window), and the
// open, close and toggle the elements asked for, run by the main window's refresh.
void FollowMiniPlayer(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context);
// Ampify's row of buttons in the mini player's display (made once, at the right of the song), or null while the
// display is not laid out. Mini player thread.
controls::StackPanel MiniButtonHost(WindowContext& context, const xaml::UIElement& content);
inline constexpr double kMiniButtonWidth = 36;  // two fit in the 76 px right of the song, at Apple's width
// How many of the players' buttons the mini player's display has room for, beside the star.
std::size_t MiniButtonRoom(const WindowContext& context);
void ReleaseMiniPlayer(WindowContext& context) noexcept;
void RunPendingMiniAction(UiService::Shared& shared);
// ui_service_mini_compact.cpp: the compact mini player, at each refresh of the mini player's window (its thread).
void FollowMiniCompact(UiService::Shared& shared, WindowContext& context, const xaml::UIElement& content);
void ReleaseMiniCompact(WindowContext& context) noexcept;
// Apple's row of controls while the mini player shows its album view (the cover over the whole window), else null.
controls::Grid MiniAlbumControls(const xaml::UIElement& content);

}  // namespace ui_service_detail

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
