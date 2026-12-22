#include "lyrics_window.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <vector>

#include "../../core/ui/lyrics_window.hpp"
#include "../../core/ui/ui_watchdog.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace comp = winrt::Microsoft::UI::Composition;
namespace hosting = xaml::Hosting;

constexpr wchar_t kListName[] = L"TimeBasedLyricsItemsControl";  // Apple's list of synced lines (docs/themes/names.md)
constexpr wchar_t kFooterName[] = L"TimeBasedLyricsFooter";      // the writers' credits after the last line
constexpr wchar_t kHostName[] = L"TimeBasedLyricsHost";  // what holds Apple's scroller, all but transparent since 1.1795
constexpr wchar_t kOverlayName[] = L"FadeOverlay";  // beside it, the copy of the lines Apple shows instead, blurred
constexpr int kSearchEvery = 4;                                   // ticks of a quarter second between two searches
constexpr std::size_t kSearchLimit = 3000;                        // elements walked in the player to find the list
constexpr std::size_t kLineSearchLimit = 40;                      // elements walked in a line to find its states
constexpr int kAreaSearchDepth = 12;                              // parents walked up from the lines to their scroller
constexpr auto kFade = std::chrono::milliseconds(250);            // a line fading in or out

std::atomic<int> g_before{kAllLines};
std::atomic<int> g_after{kAllLines};

// Interface thread only; never destroyed: it holds XAML references, released with the process.
struct Window {
    winrt::weak_ref<controls::Panel> lines;  // the list's items panel, one container per line
    winrt::weak_ref<controls::ScrollViewer> scroller;  // Apple's scroller around them
    winrt::weak_ref<xaml::UIElement> host;     // Apple's overlay and what it covers, where there is one (ShowSharp)
    winrt::weak_ref<xaml::UIElement> overlay;
    bool sharp = false;                 // Ampify shows the lines without the overlay
    std::optional<double> hostOpacity;  // Apple's own, put back when Ampify lets go
    std::optional<controls::ScrollBarVisibility> scrollBar;  // Apple's own too: its bar showed with the host
    winrt::weak_ref<xaml::UIElement> footer;           // the credits after the last line
    std::vector<xaml::VisualStateGroup> groups;  // each line's group with Apple's "Current" state, by index
    std::vector<xaml::VisualStateGroup::CurrentStateChanged_revoker> watches;
    std::optional<double> appleTop;   // Apple's own top margin on the lines, put back when Ampify lets go
    std::optional<double> ownTop;     // the one Ampify wrote there (LyricsTopRoom)
    double row = 0;                   // the height of a line of one row (RowHeight), 0 until measured
    winrt::Windows::Foundation::Size rowArea{};  // the scroller's size it was measured in
    int ticks = 0;
    bool touched = false;  // Ampify faded lines or moved them: they go back when the setting does
};

Window& State() {
    static Window* state = new Window();
    return *state;
}

bool IsCurrent(const xaml::VisualStateGroup& group) {
    xaml::VisualState state = group ? group.CurrentState() : nullptr;
    return state && state.Name() == L"Current";
}

// The states of a line: the group with a state named "Current", on its KaraokeLyricsLine a few levels down.
xaml::VisualStateGroup CurrentGroupOf(const xaml::DependencyObject& line) {
    std::vector<xaml::DependencyObject> queue{line};
    for (std::size_t i = 0; i < queue.size() && queue.size() < kLineSearchLimit; i++) {
        if (auto element = queue[i].try_as<xaml::FrameworkElement>()) {
            for (const xaml::VisualStateGroup& group : xaml::VisualStateManager::GetVisualStateGroups(element)) {
                for (const xaml::VisualState& state : group.States()) {
                    if (state.Name() == L"Current") return group;
                }
            }
        }
        int count = media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(media::VisualTreeHelper::GetChild(queue[i], child));
    }
    return nullptr;
}

xaml::FrameworkElement FindNamed(const xaml::DependencyObject& root, std::wstring_view name, std::size_t limit) {
    ampify::ActivityScope activity("full-screen lyrics search");
    std::vector<xaml::DependencyObject> queue{root};
    for (std::size_t i = 0; i < queue.size() && queue.size() < limit; i++) {
        if (auto element = queue[i].try_as<xaml::FrameworkElement>(); element && element.Name() == name) return element;
        int count = media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(media::VisualTreeHelper::GetChild(queue[i], child));
    }
    return nullptr;
}

void Apply(Window& state);

// One group per line, watched, so the lines follow Apple's sung line at once rather than at the next tick.
void WatchLines(Window& state, const controls::Panel& lines) {
    state.watches.clear();
    state.groups.clear();
    state.row = 0;
    for (const xaml::UIElement& line : lines.Children()) {
        xaml::VisualStateGroup group = CurrentGroupOf(line);
        state.groups.push_back(group);
        if (!group) continue;
        state.watches.push_back(group.CurrentStateChanged(winrt::auto_revoke, [](auto&&, auto&&) noexcept {
            try {
                Apply(State());
            } catch (...) {
            }
        }));
    }
}

void Fade(const xaml::UIElement& element, bool shown) {
    double opacity = shown ? 1.0 : 0.0;
    if (element.Opacity() == opacity) return;
    if (!element.OpacityTransition()) {
        xaml::ScalarTransition fade;
        fade.Duration(kFade);
        element.OpacityTransition(fade);
    }
    element.Opacity(opacity);
    element.IsHitTestVisible(shown);  // a line faded out takes no click: a click on a lyrics line seeks there
}

// The lines' shift, through the composition visual's Translation of their scroller. Not XAML's own Translation: a filter
// may hold the element's visual (src/win/theme/element_blur.*, the lyrics' blur), which refuses XAML's then, and its
// copies follow this one.
void Move(const xaml::UIElement& scroller, double shift) {
    // On a whole screen pixel: a shift between two drew every line resampled, softer than the text around it.
    const double scale = scroller.XamlRoot() ? scroller.XamlRoot().RasterizationScale() : 1.0;
    if (scale > 0) shift = std::round(shift * scale) / scale;
    comp::Visual visual = hosting::ElementCompositionPreview::GetElementVisual(scroller);
    hosting::ElementCompositionPreview::SetIsTranslationEnabled(scroller, true);
    winrt::Windows::Foundation::Numerics::float3 now{};
    visual.Properties().TryGetVector3(L"Translation", now);
    if (std::abs(now.y - shift) < 0.5) return;
    visual.Properties().InsertVector3(L"Translation", {now.x, static_cast<float>(shift), now.z});
}

// The height of a line of one row: the lowest of them. Measured once for a song and a size of the player: a line that
// changes height while the song plays leaves the others in place.
double RowHeight(Window& state, const controls::Panel& lines, const controls::ScrollViewer& scroller) {
    const winrt::Windows::Foundation::Size area = scroller.RenderSize();
    if (state.row > 0 && area == state.rowArea) return state.row;
    state.row = 0;
    state.rowArea = area;
    for (const xaml::UIElement& line : lines.Children()) {
        const double height = line.ActualSize().y;
        if (height > 0 && (state.row == 0 || height < state.row)) state.row = height;
    }
    return state.row;
}

// Since 1.1795 Apple shows the lines through a blurred copy that is sharp only around the sung one, and only again 0.7
// to 0.9 s after each scroll: a line was sung blurred, a short one to its end. The few lines Ampify leaves need no such
// focus, so the copy goes and the lines themselves show; Apple dims those not sung.
void ShowSharp(Window& state, bool sharp) {
    xaml::UIElement host = state.host.get();
    xaml::UIElement overlay = state.overlay.get();
    controls::ScrollViewer scroller = state.scroller.get();
    if (!host || !overlay) return;
    if (sharp) {
        if (host.Opacity() != 1) {
            state.hostOpacity = host.Opacity();
            host.Opacity(1);
        }
        if (overlay.Opacity() != 0) overlay.Opacity(0);
        if (scroller && scroller.VerticalScrollBarVisibility() != controls::ScrollBarVisibility::Hidden) {
            state.scrollBar = scroller.VerticalScrollBarVisibility();
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Hidden);
        }
    } else if (state.sharp) {
        if (state.hostOpacity) host.Opacity(*state.hostOpacity);
        overlay.Opacity(1);
        if (scroller && state.scrollBar) scroller.VerticalScrollBarVisibility(*state.scrollBar);
        state.hostOpacity.reset();
        state.scrollBar.reset();
    }
    state.sharp = sharp;
}

// The lines' top margin (LyricsTopRoom). A margin that is not Ampify's is Apple's, written since: it is followed.
void KeepRoomAbove(Window& state, const controls::ScrollViewer& scroller, int before, int after) {
    auto content = scroller.Content().try_as<xaml::FrameworkElement>();
    if (!content) return;
    xaml::Thickness margin = content.Margin();
    if (!state.appleTop || !state.ownTop || margin.Top != *state.ownTop) state.appleTop = margin.Top;
    const double top = LyricsTopRoom(*state.appleTop, scroller.ViewportHeight(), before, after);
    state.ownTop = top;
    if (margin.Top == top) return;
    margin.Top = top;
    content.Margin(margin);
}

// Apple's scroller above the lines; the list itself is as tall as all its lines.
controls::ScrollViewer ScrollerOf(const controls::Panel& lines) {
    xaml::DependencyObject at = lines;
    for (int depth = 0; at && depth < kAreaSearchDepth; depth++) {
        if (auto scroller = at.try_as<controls::ScrollViewer>()) return scroller;
        at = media::VisualTreeHelper::GetParent(at);
    }
    return nullptr;
}

// Apple's overlay over the scroller, and the panel it covers (1.1795): the two are side by side.
void FindOverlay(Window& state, const controls::ScrollViewer& scroller) {
    auto host = media::VisualTreeHelper::GetParent(scroller).try_as<xaml::FrameworkElement>();
    if (!host || host.Name() != kHostName) return;
    xaml::DependencyObject around = media::VisualTreeHelper::GetParent(host);
    const int count = around ? media::VisualTreeHelper::GetChildrenCount(around) : 0;
    for (int child = 0; child < count; child++) {
        auto element = media::VisualTreeHelper::GetChild(around, child).try_as<xaml::FrameworkElement>();
        if (!element || element.Name() != kOverlayName) continue;
        state.host = winrt::make_weak(host.as<xaml::UIElement>());
        state.overlay = winrt::make_weak(element.as<xaml::UIElement>());
        return;
    }
}

void Apply(Window& state) {
    controls::Panel lines = state.lines.get();
    if (!lines) return;
    const int before = g_before.load();
    const int after = g_after.load();
    const bool all = before == kAllLines && after == kAllLines;
    if (all && !state.touched) return;
    auto children = lines.Children();
    if (children.Size() != state.groups.size()) WatchLines(state, lines);
    SungLines sung;  // a duet can sing two lines at once: the first and the last of them
    for (std::size_t index = 0; index < state.groups.size(); index++) {
        if (!IsCurrent(state.groups[index])) continue;
        if (sung.first < 0) sung.first = static_cast<int>(index);
        sung.last = static_cast<int>(index);
    }
    for (uint32_t index = 0; index < children.Size(); index++) {
        Fade(children.GetAt(index), LyricLineShown(static_cast<int>(index), sung, before, after));
    }
    // The credits come with the last line, not over the lines above it.
    if (auto footer = state.footer.get(); footer && children.Size() > 0) {
        Fade(footer, LyricLineShown(static_cast<int>(children.Size()) - 1, sung, before, after));
    }
    state.touched = !all;
    controls::ScrollViewer scroller = state.scroller.get();
    if (!scroller) return;
    KeepRoomAbove(state, scroller, before, after);
    // Apple scrolls the top of the sung line to that margin.
    const double row = RowHeight(state, lines, scroller);
    Move(scroller, LyricsCentringShift(state.ownTop.value_or(0), row, scroller.ActualHeight(), before, after));
    ShowSharp(state, before != kAllLines && after != kAllLines);
}

}  // namespace

void FollowLyricsWindow(const xaml::UIElement& root) noexcept {
    try {
        Window& state = State();
        controls::Panel lines = state.lines.get();
        bool attached = lines && lines.XamlRoot();
        if (!attached) {
            const bool wanted = g_before.load() != kAllLines || g_after.load() != kAllLines;
            if (!wanted || !root || state.ticks++ % kSearchEvery != 0) return;
            auto list = FindNamed(root, kListName, kSearchLimit).try_as<controls::ItemsControl>();
            lines = list ? list.ItemsPanelRoot() : nullptr;
            controls::ScrollViewer scroller = lines ? ScrollerOf(lines) : nullptr;
            if (!scroller) return;
            ShowSharp(state, false);  // Apple may keep the overlay and replace only the lines
            state.lines = winrt::make_weak(lines);
            state.scroller = winrt::make_weak(scroller);
            state.host = nullptr;
            state.overlay = nullptr;
            FindOverlay(state, scroller);
            auto footer = FindNamed(scroller, kFooterName, kSearchLimit);
            state.footer = footer ? winrt::make_weak(footer.as<xaml::UIElement>()) : winrt::weak_ref<xaml::UIElement>{};
            state.groups.clear();
            state.watches.clear();
            state.appleTop.reset();
            state.ownTop.reset();
            state.touched = false;
        }
        Apply(state);
    } catch (...) {
    }
}

void ReleaseLyricsWindow() noexcept {
    try {
        Window& state = State();
        if (controls::Panel lines = state.lines.get(); lines && state.touched) {
            for (const xaml::UIElement& line : lines.Children()) Fade(line, true);
            if (auto footer = state.footer.get()) Fade(footer, true);
            if (auto scroller = state.scroller.get()) {
                KeepRoomAbove(state, scroller, kAllLines, kAllLines);
                Move(scroller, 0);
            }
        }
        ShowSharp(state, false);
        state.watches.clear();
        state.groups.clear();
        state.appleTop.reset();
        state.ownTop.reset();
        state.lines = nullptr;
        state.scroller = nullptr;
        state.host = nullptr;
        state.overlay = nullptr;
        state.footer = nullptr;
        state.touched = false;
        state.ticks = 0;
    } catch (...) {
    }
}

void SetLyricsWindow(int before, int after) noexcept {
    g_before = before;
    g_after = after;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
