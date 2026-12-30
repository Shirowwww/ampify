// Written against the C++/WinRT projection of the Windows App SDK. WinUI 3 does not always do what its documentation
// says: the comments below note where.

#if defined(AMPIFY_WITH_XAML)

#include "xaml_backend.hpp"
#include "xaml_ending.hpp"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <set>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Navigation.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/ui/color_extract.hpp"
#include "../../core/player/now_playing.hpp"
#include "../../core/theme/colour_keys.hpp"
#include "../../core/theme/pane.hpp"
#include "../../core/theme/properties.hpp"
#include "../../core/theme/selector.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/ui_render/render_tree.hpp"
#include "../apple/blended_video.hpp"
#include "../apple/playing_bars.hpp"
#include "../artwork/artwork_cap.hpp"
#include "../artwork/artwork_passthrough.hpp"
#include "../theme/mix_glow.hpp"
#include "../player/player_controls.hpp"
#include "../ui/ui_renderer_playing.hpp"
#include "../sidebar/sidebar_hover.hpp"
#include "xaml_host.hpp"
#include "xaml_backend_detail.hpp"

namespace ampify::win {

using namespace xaml_detail;

namespace {

// The application's resources as the main window's thread sees them, by COM identity only (never called from another
// thread). WinUI is expected to give each interface thread its own copy, as UWP did for each view: the mini player's
// thread writing the theme into its copy is what colours it. When a build of WinUI shares one copy, the main window's
// backend alone writes it.
std::atomic<void*> g_mainResources{nullptr};

}  // namespace

bool XamlTreeBackend::Attach(WindowRole role) {
    if (WindowClosed()) return false;
    xaml::Window window = AppWindowOf(role);
    if (!window) return false;
    void* resources = winrt::get_abi(xaml::Application::Current().Resources());
    if (role == WindowRole::Main) {
        g_mainResources = resources;
    } else {
        void* main = g_mainResources.load();
        m_sharedResources = !main || main == resources;  // the main window not themed yet: nothing is assumed
    }
    m_role = role;
    m_window = winrt::make_weak(window);
    // Apple's full-screen player is themed from the main window's pass (its content is walked with it): its loops turn
    // while it shows, even with the main window hidden behind it (the record of Spinning artwork, issue #13).
    m_animations.WindowShown([handle = WindowHandle(window), role] {
        if (!handle || WindowOnScreen(handle)) return true;
        if (role != WindowRole::Main) return false;
        HWND player = WindowHandle(AppWindowOf(WindowRole::Player));
        return player && WindowOnScreen(player);
    });
    // Walking or writing the tree while Apple Music closes crashed it in Microsoft.UI.Xaml.dll.
    std::shared_ptr<bool> closed = m_closed;
    window.Closed([closed](IInspectable const&, xaml::WindowEventArgs const&) noexcept { *closed = true; });
    std::weak_ptr<bool> alive = m_alive;
    window.SizeChanged([this, alive](IInspectable const&, xaml::WindowSizeChangedEventArgs const&) noexcept {
        if (!alive.expired()) OnSizeChanged();
    });
    return true;
}

std::optional<theme::ViewSize> XamlTreeBackend::WindowSize() {
    try {
        xaml::Window window = m_window.get();
        if (!window) return std::nullopt;
        winrt::Windows::Foundation::Rect bounds = window.Bounds();
        return theme::ViewSize{bounds.Width, bounds.Height, SidebarKeptFolded(), SidebarOverPages()};
    } catch (...) {
        return std::nullopt;
    }
}

// The answer of each watched query, then whether the sidebar stands over the pages when the theme reads that.
std::vector<bool> XamlTreeBackend::MediaAnswers() {
    std::vector<bool> answers;
    std::optional<theme::ViewSize> size = WindowSize();
    for (const theme::MediaQuery& query : m_mediaQueries) answers.push_back(size && query.Matches(size->width, size->height, size->sidebarFolded));
    if (m_watchOverPages) answers.push_back(size && size->sidebarOverPages);
    return answers;
}

void XamlTreeBackend::WatchSize(const std::vector<theme::MediaQuery>& queries) {
    if (queries == m_mediaQueries) return;
    m_mediaQueries = queries;
    m_mediaAnswers = MediaAnswers();
}

void XamlTreeBackend::WatchSidebarOverPages(bool watch) {
    if (watch == m_watchOverPages) return;
    m_watchOverPages = watch;
    m_mediaAnswers = MediaAnswers();
}

void XamlTreeBackend::WatchPlacement(const std::vector<theme::Placement>& placements) {
    // None may also follow a list with one missed, kept as an empty m_placements: its handlers go all the same.
    if (placements == m_placements && !placements.empty()) return;
    m_placementSizes.clear();
    bool all = true;
    std::weak_ptr<bool> alive = m_alive;
    for (const theme::Placement& placement : placements) {
        try {
            auto parent = Resolve(placement.parent).try_as<xaml::FrameworkElement>();
            if (!parent) {
                all = false;
                continue;
            }
            m_placementSizes.push_back(parent.SizeChanged(
                winrt::auto_revoke, [this, alive, placement](IInspectable const&, xaml::SizeChangedEventArgs const&) noexcept {
                    if (!alive.expired()) PlaceAgain(placement);
                }));
        } catch (...) {
            all = false;  // gone since the snapshot
        }
    }
    // One missed is watched at the next pass, which gives the same placements again.
    m_placements = all ? placements : std::vector<theme::Placement>{};
}

// Each step of a dragged sidebar resizes the page column: a whole pass for each cost 130 to 210 ms, and the edge fell
// behind the pointer. Only the margin the pass would write is written, at once.
void XamlTreeBackend::PlaceAgain(const theme::Placement& placement) noexcept {
    try {
        SettlePlacements();
        if (!Place(placement)) SchedulePass(0);  // not laid out, or gone: the pass places it
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

bool XamlTreeBackend::Place(const theme::Placement& placement) {
    std::optional<theme::NodeBox> box = Box(placement.parent);
    std::optional<theme::ViewSize> size = WindowSize();
    if (!box || !size || placement.margin.empty()) return false;
    std::optional<std::string> text =
        theme::WindowInsetMargin(placement.margin, placement.left, placement.right, *box, size->width);
    if (!text) return false;
    std::string& placed = m_placedMargins[placement.element];
    if (placed == *text) return true;
    placed = *text;
    return Write(placement.element, "Margin", theme::Value{theme::ValueKind::Thickness, *text});
}

// The sidebar slides open or shut once the column has its new size, and the column moves with it without another change
// of size: the bar stayed off centre until the next pass, three seconds later. It is followed until the slide ends.
void XamlTreeBackend::SettlePlacements() {
    constexpr int kTicks = 30;
    constexpr auto kEvery = std::chrono::milliseconds(16);
    if (m_placements.empty()) return;
    m_settleTicks = kTicks;
    m_placedMargins.clear();  // a pass may have written others since
    if (!m_settle) {
        m_settle = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
        m_settle.Interval(kEvery);
        OnUiTick(m_settle, [this, alive = std::weak_ptr<bool>(m_alive)](auto const& timer, auto const&) {
            if (alive.expired() || WindowClosed() || m_settleTicks-- <= 0) return timer.Stop();
            for (const theme::Placement& placement : m_placements) Place(placement);
        });
    }
    m_settle.Start();
}

// Resizing fires many times a second: only a change of answer costs a pass.
void XamlTreeBackend::OnSizeChanged() noexcept {
    try {
        if (m_mediaQueries.empty() && !m_watchOverPages) return;
        std::vector<bool> answers = MediaAnswers();
        if (answers == m_mediaAnswers) return;
        m_mediaAnswers = std::move(answers);
        SchedulePass(0);
        SettlePlacements();
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

bool XamlTreeBackend::SetAppMode(std::optional<bool> dark) {
    if (WindowClosed()) return false;
    bool refresh = std::exchange(m_resourcesDirty, false);
    xaml::FrameworkElement root = m_modeRoot.get();
    if (!root) {
        if (xaml::Window window = m_window.get()) root = window.Content().try_as<xaml::FrameworkElement>();
        if (!root) return false;
        if (dark) {
            m_modeRoot = winrt::make_weak(root);
            m_modeOriginal = root.RequestedTheme();
        }
    }
    xaml::ElementTheme wanted = root.RequestedTheme();
    if (!dark) {
        if (m_modeOriginal) wanted = *m_modeOriginal;
        m_modeRoot = nullptr;
        m_modeOriginal.reset();
    } else {
        wanted = *dark ? xaml::ElementTheme::Dark : xaml::ElementTheme::Light;
    }
    if (refresh) {
        m_refreshReason = m_dirtyReason + (m_dirtyCount > 1 ? " and " + std::to_string(m_dirtyCount - 1) + " more" : "");
        // {ThemeResource} is resolved again on a change of mode only: the other mode for a moment, then the wanted one.
        bool shownDark = root.ActualTheme() == xaml::ElementTheme::Dark;
        root.RequestedTheme(shownDark ? xaml::ElementTheme::Light : xaml::ElementTheme::Dark);
    }
    const bool moved = refresh || root.RequestedTheme() != wanted;
    if (moved) root.RequestedTheme(wanted);
    if (refresh) {
        ReadOwnModesAgain();
        ReadPopupsAgain(root.XamlRoot());
    }
    if (moved) SettleGivenBack(root.ActualTheme() == xaml::ElementTheme::Dark);
    SetCaptionMode(dark);
    return refresh;
}

namespace {

using ColourRef = winrt::Windows::Foundation::IReference<winrt::Windows::UI::Color>;

std::string ColourText(const ColourRef& colour) {
    return colour ? ampify::win::ColourText(colour.Value()) : "unset";
}

ColourRef Grey(std::uint8_t alpha, std::uint8_t value) {
    return ColourRef(winrt::Windows::UI::Color{alpha, value, value, value});
}

// True once the page holds more than the few elements of an empty one. Stops counting there, so it costs little at
// each layout.
bool PageBuilt(const xaml::DependencyObject& page) {
    constexpr std::size_t kEmptyPage = 60;
    std::vector<xaml::DependencyObject> found{page};
    for (std::size_t next = 0; next < found.size(); next++) {
        const int count = media::VisualTreeHelper::GetChildrenCount(found[next]);
        if (found.size() + static_cast<std::size_t>(count) > kEmptyPage) return true;
        const xaml::DependencyObject parent = found[next];
        for (int i = 0; i < count; i++) found.push_back(media::VisualTreeHelper::GetChild(parent, i));
    }
    return false;
}

}  // namespace

// The system draws the caption buttons from the title bar's colours, not from the XAML tree, and Apple Music sets them
// for the system's mode: black on the dark themes of a PC in light mode. They follow the theme's mode, with the
// alphas Apple uses (0x33 under the pointer, 0x66 pressed), and get the app's own back when the theme goes. Only on a
// window whose content runs under the system's title bar: the others draw their own caption.
void XamlTreeBackend::SetCaptionMode(std::optional<bool> dark) {
    try {
        xaml::Window window = m_window.get();
        if (!window || (!dark && !m_captionOriginal)) return;
        auto bar = window.AppWindow().TitleBar();
        // A window that keeps the system's title bar and hides it itself (the mini player draws its own buttons): a
        // colour written there brings the system's bar back over the window's top (issue #8).
        if (!m_captionOriginal && !bar.ExtendsContentIntoTitleBar()) return;
        if (dark && !m_captionOriginal) {
            m_captionOriginal = CaptionColours{bar.ButtonForegroundColor(), bar.ButtonHoverForegroundColor(),
                                               bar.ButtonHoverBackgroundColor(), bar.ButtonPressedForegroundColor(),
                                               bar.ButtonPressedBackgroundColor()};
            m_captionNote = "Themes: caption buttons follow the theme's mode (the app's foreground was " +
                            ColourText(m_captionOriginal->foreground) + ")";
        }
        if (!dark) {
            WriteCaption(bar, Restored(bar));
            m_captionOriginal.reset();
            m_captionWritten.reset();
            return;
        }
        std::uint8_t ink = *dark ? 0xFF : 0x00;
        m_captionWritten = CaptionColours{Grey(0xFF, ink), Grey(0xFF, ink), Grey(0x33, ink), Grey(0xFF, ink), Grey(0x66, ink)};
        WriteCaption(bar, *m_captionWritten);
    } catch (...) {
        // The title bar refuses the colours: Windows keeps its own.
    }
}

// The app's colours back, except where the app wrote its own since (a change of the system's mode): those stay.
XamlTreeBackend::CaptionColours XamlTreeBackend::Restored(const winrt::Microsoft::UI::Windowing::AppWindowTitleBar& bar) const {
    CaptionColours restore = *m_captionOriginal;
    CaptionColours written = m_captionWritten.value_or(restore);
    auto keepApps = [](ColourRef& target, const ColourRef& now, const ColourRef& ours) {
        if (!SameColour(now, ours)) target = now;
    };
    keepApps(restore.foreground, bar.ButtonForegroundColor(), written.foreground);
    keepApps(restore.hoverForeground, bar.ButtonHoverForegroundColor(), written.hoverForeground);
    keepApps(restore.hoverBackground, bar.ButtonHoverBackgroundColor(), written.hoverBackground);
    keepApps(restore.pressedForeground, bar.ButtonPressedForegroundColor(), written.pressedForeground);
    keepApps(restore.pressedBackground, bar.ButtonPressedBackgroundColor(), written.pressedBackground);
    return restore;
}

// Writes only the colours that differ: each write makes the system draw the caption buttons again.
void XamlTreeBackend::WriteCaption(const winrt::Microsoft::UI::Windowing::AppWindowTitleBar& bar,
                                   const CaptionColours& wanted) {
    if (!SameColour(bar.ButtonForegroundColor(), wanted.foreground)) bar.ButtonForegroundColor(wanted.foreground);
    if (!SameColour(bar.ButtonHoverForegroundColor(), wanted.hoverForeground)) {
        bar.ButtonHoverForegroundColor(wanted.hoverForeground);
    }
    if (!SameColour(bar.ButtonHoverBackgroundColor(), wanted.hoverBackground)) {
        bar.ButtonHoverBackgroundColor(wanted.hoverBackground);
    }
    if (!SameColour(bar.ButtonPressedForegroundColor(), wanted.pressedForeground)) {
        bar.ButtonPressedForegroundColor(wanted.pressedForeground);
    }
    if (!SameColour(bar.ButtonPressedBackgroundColor(), wanted.pressedBackground)) {
        bar.ButtonPressedBackgroundColor(wanted.pressedBackground);
    }
}

xaml::DependencyObject XamlTreeBackend::Resolve(theme::NodeId id) const {
    // A decor first: its id is the address of a new Image, which may be that of an element of the last snapshot
    // destroyed since, still listed in m_elements with a dead reference.
    for (const auto& [key, decor] : m_decors) {
        if (decor.imageId == id) return decor.image;
    }
    if (auto held = m_held.find(id); held != m_held.end()) return held->second;
    auto it = m_elements.find(id);
    if (it != m_elements.end()) return it->second.get();  // null when the element has been destroyed since the snapshot
    // An element written to or followed for :hover may be out of the last snapshot and still alive: the entry of a
    // closed menu, a row scrolled away.
    if (auto touched = m_touched.find(id); touched != m_touched.end()) return touched->second.get();
    auto hover = m_hoverHandlers.find(id);
    if (hover != m_hoverHandlers.end()) {
        if (xaml::UIElement element = hover->second.element.get()) return element;
    }
    return nullptr;
}

theme::Value XamlTreeBackend::Keep(IInspectable object) {
    return m_kept.Keep(ComIdentity(object), object);
}

void XamlTreeBackend::Remember(theme::NodeId id, std::string_view property, const theme::Value& value, IInspectable object) {
    Written written{value, std::move(object), {}};
    if (xaml::DependencyObject element = Resolve(id)) written.element = winrt::make_weak(element);
    m_written[std::make_pair(id, std::string(property))] = std::move(written);
}

std::optional<theme::Value> XamlTreeBackend::Recognize(theme::NodeId id, std::string_view property,
                                                       const IInspectable& object) const {
    auto it = m_written.find(std::make_pair(id, std::string(property)));
    if (it == m_written.end() || it->second.object != object) return std::nullopt;
    return it->second.value;
}

void XamlTreeBackend::Forget(theme::NodeId id, std::string_view property) {
    m_written.erase(std::make_pair(id, std::string(property)));
}

// An id is an address: the value must have been written to this very element.
bool XamlTreeBackend::CollapsedHere(theme::NodeId id, const xaml::UIElement& element) const {
    auto it = m_written.find(std::make_pair(id, std::string("Visibility")));
    return it != m_written.end() && it->second.element.get() == element;
}

void XamlTreeBackend::WatchChanges(std::function<void()> pass, std::function<bool()> rows) {
    m_pass = std::move(pass);
    m_rowsPass = std::move(rows);
}

void XamlTreeBackend::Watch(const xaml::DependencyObject& object, theme::NodeId id, const std::string& type) {
    if (type != "Frame" && type != "ListView" && type != "GridView" && type != "ItemsRepeater") return;
    if (auto known = m_watched.find(id); known != m_watched.end() && known->second.get() == object) return;
    // The handlers run inside Apple Music's XAML: SchedulePass lets nothing escape, and the weak pointer makes them
    // do nothing once the backend is gone, as for the hover handlers.
    std::weak_ptr<bool> alive = m_alive;
    try {
        if (auto frame = object.try_as<controls::Frame>()) {
            frame.Navigated([this, alive](IInspectable const& sender, auto const& args) noexcept {
                if (alive.expired()) return;
                SchedulePass(2);
                try {
                    WatchPageBuild(sender.as<controls::Frame>(), args.Content().template try_as<xaml::DependencyObject>());
                } catch (...) {
                    // The scheduled passes still theme the page.
                }
            });
        } else if (auto list = object.try_as<controls::ListViewBase>()) {
            list.ContainerContentChanging([this, alive](auto const&, auto const& args) noexcept {
                if (alive.expired()) return;
                try {
                    if (!args.InRecycleQueue()) RowBuilt(args.ItemContainer());
                } catch (...) {
                    SchedulePass(0);
                }
            });
        } else if (auto repeater = object.try_as<controls::ItemsRepeater>()) {
            repeater.ElementPrepared([this, alive](auto const&, auto const& args) noexcept {
                if (alive.expired()) return;
                try {
                    RowBuilt(args.Element());
                } catch (...) {
                    SchedulePass(0);
                }
            });
        } else {
            return;
        }
    } catch (...) {
        return;
    }
    m_watched[id] = winrt::make_weak(object);
}

void XamlTreeBackend::FollowAppleRewrites(theme::NodeId id, const xaml::DependencyObject& object,
                                          std::string_view property) {
    // Apple writes a lyrics line's alignment again in code (wrapped rows went back to the left for up to a tick).
    auto text = object.try_as<controls::TextBlock>();
    if (!text || property != "TextAlignment") return;
    if (auto known = m_rewritesFollowed.find(id); known != m_rewritesFollowed.end()) {
        if (known->second.text.get() == text) return;
        StopFollowingRewrites(id);
    }
    std::weak_ptr<bool> alive = m_alive;
    RewriteFollow follow{winrt::make_weak(text)};
    try {
        follow.token = text.RegisterPropertyChangedCallback(controls::TextBlock::TextAlignmentProperty(),
                                                            [this, alive](auto const&, auto const&) noexcept {
                                                                if (!alive.expired()) SchedulePass(0);
                                                            });
    } catch (...) {
        return;
    }
    m_rewritesFollowed[id] = std::move(follow);
}

void XamlTreeBackend::StopFollowingRewrites(theme::NodeId id) noexcept {
    auto known = m_rewritesFollowed.find(id);
    if (known == m_rewritesFollowed.end()) return;
    try {
        if (controls::TextBlock text = known->second.text.get()) {
            text.UnregisterPropertyChangedCallback(controls::TextBlock::TextAlignmentProperty(), known->second.token);
        }
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    m_rewritesFollowed.erase(known);
}

// The theme's value is gone: nothing of Ampify's keeps it up any more (an alignment followed, a `visible` held).
void XamlTreeBackend::GaveBack(theme::NodeId id, std::string_view property) {
    if (property == "TextAlignment") StopFollowingRewrites(id);
    if (property == "Visibility") ReleaseVisible(id);
}

void XamlTreeBackend::SchedulePass(int followUps) noexcept {
    try {
        if (WindowClosed() || !m_pass) return;
        m_wholeDue = true;
        StartPassTimer(followUps);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

// A row that scrolling builds or fills again. Only the rows are gone over while they keep coming; the follow-up goes
// over the whole window once they stop.
void XamlTreeBackend::RowBuilt(const xaml::DependencyObject& row) noexcept {
    try {
        if (!m_rowsPass || !row) {
            SchedulePass(0);
            return;
        }
        if (WindowClosed()) return;
        m_changedRows.push_back(winrt::make_weak(row));
        StartPassTimer(1);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

void XamlTreeBackend::StartPassTimer(int followUps) {
    // 60 ms groups the events of one scroll step or one page build; the follow-ups catch a page that fills in later
    // (its data arrives after the navigation).
    constexpr auto kSoon = std::chrono::milliseconds(60);
    m_followUps = std::max(m_followUps, followUps);
    if (!m_passTimer) {
        xaml::Window window = m_window.get();
        if (!window) return;
        m_passTimer = window.DispatcherQueue().CreateTimer();
        m_passTimer.IsRepeating(false);
        std::weak_ptr<bool> alive = m_alive;
        OnUiTick(m_passTimer, [this, alive](auto const&, auto const&) noexcept {
            if (!alive.expired()) RunPass();
        });
    }
    if (m_passTimer.IsRunning()) {
        if (!m_followUpDue) return;  // a pass is already due: this change rides along
        m_followUps++;               // it comes sooner, and the follow-up after it
        m_passTimer.Stop();
    }
    m_followUpDue = false;
    m_passTimer.Interval(kSoon);
    m_passTimer.Start();
}

void XamlTreeBackend::RunPass() noexcept {
    constexpr auto kFollowUp = std::chrono::milliseconds(450);
    try {
        if (WindowClosed() || !m_pass) return;
        const bool whole = std::exchange(m_followUpDue, false) || std::exchange(m_wholeDue, false);
        if (whole || !PassOverRows()) {
            m_wholeDue = false;
            m_changedRows.clear();
            ApplyPass();
        }
        if (m_followUps > 0 && m_passTimer) {
            m_followUps--;
            m_followUpDue = true;
            m_passTimer.Interval(kFollowUp);
            m_passTimer.Start();
        }
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

bool XamlTreeBackend::PassOverRows() noexcept {
    try {
        if (m_inPass) return true;  // never while a timer runs: the follow-up comes all the same
        Passing mark(*this);
        return m_rowsPass();
    } catch (...) {
        return false;  // a row torn down meanwhile: the whole pass is due
    }
}

void XamlTreeBackend::ApplyPass() {
    if (m_inPass) return;
    Passing mark(*this);
    m_pass();
}

void XamlTreeBackend::WatchPageBuild(const controls::Frame& frame, const xaml::DependencyObject& page) {
    constexpr auto kLongest = std::chrono::seconds(10);  // a slow network: the passes after changes take over
    m_newPageLaidOut.revoke();
    if (!page) return;
    m_newPage = winrt::make_weak(page);
    m_newPageEmpty = true;
    m_newPageUntil = std::chrono::steady_clock::now() + kLongest;
    std::weak_ptr<bool> alive = m_alive;
    m_newPageLaidOut = frame.LayoutUpdated(winrt::auto_revoke, [this, alive](auto const&, auto const&) noexcept {
        if (!alive.expired()) OnPageLayout();
    });
}

// Apple Music shows an empty page (4 elements, an opaque background) until its data arrives, then builds it whole: a
// pass at each of the two themes it before it shows, where a timer let Apple's own colours through for up to 0.4 s.
// LayoutUpdated tells when, but is a part of the layout, which WinUI ends Apple Music for at its 250th step. Apple's
// own pages reach the 249th: sizes written there were one too many.
void XamlTreeBackend::OnPageLayout() noexcept {
    try {
        xaml::DependencyObject page = m_newPage.get();
        if (!page || WindowClosed() || std::chrono::steady_clock::now() > m_newPageUntil) {
            m_newPageLaidOut.revoke();
            return;
        }
        if (m_newPageFrame || (!m_newPageEmpty && !PageBuilt(page))) return;
        std::weak_ptr<bool> alive = m_alive;
        m_newPageFrame = media::CompositionTarget::Rendering(winrt::auto_revoke, [this, alive](auto&&, auto&&) noexcept {
            if (!alive.expired()) ThemeNewPage();
        });
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

// Rendering comes once the layout is over, in the same frame and before it is drawn; what is written here gets a layout
// of its own, with all its steps.
void XamlTreeBackend::ThemeNewPage() noexcept {
    try {
        m_newPageFrame.revoke();
        xaml::DependencyObject page = m_newPage.get();
        if (!page || WindowClosed()) return;
        const bool built = PageBuilt(page);
        m_newPageEmpty = false;
        if (built) m_newPageLaidOut.revoke();
        ApplyPass();
        if (built) SchedulePass(1);  // its cover, not decoded yet, and what else fills in
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

// Remembers each popup open now, except Ampify's own (its dialogs aside) and another mod's. True when one of them has opened since the
// last look: WinUI puts a menu's entries back into it at each opening, and Apple Music sets their colours again.
bool XamlTreeBackend::LearnPopups(const xaml::XamlRoot& root) {
    std::erase_if(m_popups, [](const auto& popup) { return !popup.get(); });
    std::vector<void*> open;
    bool opened = false;
    if (root) {
        for (const primitives::Popup& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
            auto child = popup.Child().try_as<xaml::FrameworkElement>();
            std::string name = child ? Utf8(child.Name()) : std::string();
            if (uirender::IsAmpifyOrModName(name) && !uirender::IsDialogName(name)) continue;
            void* identity = winrt::get_abi(popup.as<winrt::Windows::Foundation::IUnknown>());
            open.push_back(identity);
            if (std::find(m_openPopups.begin(), m_openPopups.end(), identity) == m_openPopups.end()) opened = true;
            if (std::none_of(m_popups.begin(), m_popups.end(), [&](const auto& kept) { return kept.get() == popup; })) {
                m_popups.push_back(winrt::make_weak(popup));
            }
        }
    }
    m_openPopups = std::move(open);
    return opened;
}

// A popup opened by a click or a key is looked for once the input has been dealt with (handled events too: the button
// that opens a flyout marks its click handled). The others, such as a tooltip or a submenu that opens under the
// pointer, within a quarter of a second.
void XamlTreeBackend::WatchPopups(const xaml::UIElement& content) {
    constexpr auto kPopupCheck = std::chrono::milliseconds(250);
    if (m_inputRoot.get() == content) return;
    std::weak_ptr<bool> alive = m_alive;
    if (!m_popupTimer) {
        m_popupTimer = content.DispatcherQueue().CreateTimer();
        m_popupTimer.Interval(kPopupCheck);
        OnUiTick(m_popupTimer, [this, alive](auto const&, auto const&) noexcept {
            if (!alive.expired()) CheckPopups();
        });
        m_popupTimer.Start();
    }
    auto check = [this, alive](IInspectable const&, auto const&) noexcept {
        try {
            if (alive.expired() || WindowClosed()) return;
            xaml::Window window = m_window.get();
            if (!window) return;
            TryEnqueueUi(window.DispatcherQueue(), winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                                                [this, alive]() noexcept {
                                                    if (!alive.expired()) CheckPopups();
                                                });
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    content.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                       winrt::box_value(xaml::Input::PointerEventHandler(check)), true);
    content.AddHandler(xaml::UIElement::KeyUpEvent(), winrt::box_value(xaml::Input::KeyEventHandler(check)), true);
    m_inputRoot = winrt::make_weak(content);
}

// A popup that opens gets a pass now, and another once its content is filled in.
void XamlTreeBackend::CheckPopups() noexcept {
    try {
        if (WindowClosed() || !WindowShown()) return;  // a hidden window opens no menu
        xaml::Window window = m_window.get();
        if (!window) return;
        xaml::UIElement content = window.Content();
        if (content && LearnPopups(content.XamlRoot())) SchedulePass(1);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

bool XamlTreeBackend::WindowShown() const {
    try {
        xaml::Window window = m_window.get();
        xaml::UIElement content = window ? window.Content() : nullptr;
        xaml::XamlRoot root = content ? content.XamlRoot() : nullptr;
        if (!root || root.IsHostVisible()) return true;
        // Hidden while Apple's full-screen player stands in its place: this window's passes theme that player (its
        // content is walked from here, on this thread), so they go on (minimal-fullscreen did nothing there).
        if (m_role != WindowRole::Main) return false;
        xaml::Window player = AppWindowOf(WindowRole::Player);
        if (!player || !player.DispatcherQueue().HasThreadAccess()) return false;
        xaml::UIElement shown = player.Content();
        return shown && shown.XamlRoot() && shown.XamlRoot().IsHostVisible();
    } catch (...) {
        return true;
    }
}

// A property Apple Music's element refuses (E_ACCESSDENIED, a sealed object, a value out of range) throws: it only
// costs that value, reported by the engine as refused, never the rest of the pass.
std::optional<theme::Value> XamlTreeBackend::Read(theme::NodeId id, std::string_view property) {
    try {
        return m_hover.Read(id, property, *this);
    } catch (...) {
        return std::nullopt;
    }
}

bool XamlTreeBackend::Write(theme::NodeId id, std::string_view property, const theme::Value& value) {
    try {
        // The theme's first background takes the place of Apple's at once: Play eased from white on each new page. The
        // states' values go to WriteRaw on their own, and keep the transition.
        std::optional<StillBackground> still;
        if (property == "Background" && !m_written.count({id, std::string(property)})) {
            if (xaml::DependencyObject object = Resolve(id)) still.emplace(object);
        }
        if (!m_hover.Write(id, property, value, *this)) return false;
        if (auto it = m_elements.find(id); it != m_elements.end()) m_touched.insert_or_assign(id, it->second);
        return true;
    } catch (...) {
        return false;
    }
}

bool XamlTreeBackend::DrawsDark(theme::NodeId id) {
    try {
        auto element = Resolve(id).try_as<xaml::FrameworkElement>();
        return element && element.ActualTheme() == xaml::ElementTheme::Dark;
    } catch (...) {
        return false;
    }
}

bool XamlTreeBackend::Alive(theme::NodeId id) {
    try {
        return static_cast<bool>(Resolve(id));
    } catch (...) {
        return false;
    }
}

// The inspector, once per dump, and the parent of an element a window inset places. An element out of the live tree (a
// closed menu's entries) throws and has none.
std::optional<theme::NodeBox> XamlTreeBackend::Box(theme::NodeId id) {
    try {
        auto element = Resolve(id).try_as<xaml::FrameworkElement>();
        if (!element || !element.XamlRoot()) return std::nullopt;
        winrt::Windows::Foundation::Point origin =
            element.TransformToVisual(nullptr).TransformPoint(winrt::Windows::Foundation::Point{0, 0});
        return theme::NodeBox{origin.X, origin.Y, element.ActualWidth(), element.ActualHeight()};
    } catch (...) {
        return std::nullopt;
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
