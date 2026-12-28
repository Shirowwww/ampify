// Written against the C++/WinRT projection of Windows App SDK 1.8. Apple's interfaces are called by vtable slot, with
// the identifiers and slots of src/core/player/amp_abi.hpp (checked against tests/data/apple/winmd/AMP.UI.Views.txt by a test).

#if defined(AMPIFY_WITH_XAML)

#include "apple_player.hpp"
#include "../xaml/xaml_ending.hpp"

// The WinRT headers come before windows.h: its GetClassName macro would rename IAutomationPeer::GetClassName in some
// of them and not in others (the error the CI's build without UNICODE gave).
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Provider.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.System.h>

#include <windows.h>
#include <dwmapi.h>
#include <unknwn.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../core/player/amp_abi.hpp"
#include "../../core/ui/ui_watchdog.hpp"
#include "../lyrics/lyrics_window.hpp"
#include "player_controls.hpp"
#include "player_fill.hpp"
#include "../artwork/sharp_artwork.hpp"
#include "../xaml/winrt_abi.hpp"
#include "../system/win_common.hpp"
#include "../xaml/xaml_chrome.hpp"

namespace ampify::win {

namespace {

namespace dispatching = winrt::Microsoft::UI::Dispatching;
namespace windowing = winrt::Microsoft::UI::Windowing;
namespace xaml = winrt::Microsoft::UI::Xaml;

constexpr auto kPollStep = std::chrono::milliseconds(50);
constexpr int kPollTicks = 60;  // 3 s for Apple to create the window and give it its FullScreen presenter
// Apple may also show it as an ordinary window stretched over the screen, and leave it so: taken as it is once it
// has stayed that way this long, rather than waited for in vain (seen on a second, upright screen).
constexpr int kOverlappedTicks = 12;  // 600 ms
constexpr auto kReportDelay = std::chrono::seconds(1);
constexpr auto kWatchStep = std::chrono::milliseconds(250);  // while laid out: notices the close soon enough
constexpr int kPressReports = 3;     // presses described in the log, to see what takes them
constexpr int kSearchLimit = 4000;   // elements walked to find Apple's close button
constexpr int kSettleTicks = 4;      // a second
constexpr int kCaptionEvery = 2;    // half a second
constexpr int kArtworkEvery = 4;    // a second
constexpr int kDragStart = 4;       // pixels the pointer moves, button down, before the window follows: a click stays one

// Interface thread only. Never freed: releasing WinRT objects while the process exits can crash it.
struct Placement {
    dispatching::DispatcherQueueTimer timer{nullptr};
    int ticks = 0;
    int overlappedTicks = 0;  // ticks the window was shown without the FullScreen presenter (kOverlappedTicks)
    uirender::PlayerMode mode = uirender::PlayerMode::Window;
    bool laid = false;           // Ampify placed the player: the timer now follows it until it closes
    bool everLaid = false;       // Ampify placed it once: Apple then shows it again with Ampify's presenter
    bool followFailed = false;   // a tick that followed it failed: logged once
    bool reportPending = false;  // the log says where the window is a second after it was placed
    std::chrono::steady_clock::time_point reportAt;
    bool mainWasZoomed = false;  // the main window the player replaced was maximized
    RECT lastRect{};             // where the player was last seen, for the main window it replaced
    RECT laidRect{};             // where the player settled once laid out: still there if the person moved nothing
    bool playerZoomed = false;   // the player was last seen maximized
    bool filled = false;         // Ampify's button filled the screen with it (SetFilled)
    RECT windowRect{};           // where it was as a window, for the way back
    bool windowZoomed = false;   // that window was maximized
    HWND settleMain = nullptr;   // the main window put back where the player was, while it settles (Settle)
    int settleTicks = 0;
    HWND main = nullptr;
    winrt::weak_ref<xaml::UIElement> mainRoot;  // the main window's content, whose shuffle and repeat the player gets
    Journal* journal = nullptr;
    winrt::weak_ref<xaml::UIElement> hookedRoot;  // the content that already has the press and Escape handlers
    int pressReports = 0;
    int dragReports = 0;
    bool dragArmed = false;  // the left button went down outside the controls
    bool dragging = false;   // past kDragStart: the window follows the pointer
    POINT pressCursor{};     // screen coordinates of the press
    POINT windowOrigin{};    // the window's top left corner at the press
    bool captionSet = false;      // the background is a caption for Windows (SetCaption): Ampify moves nothing itself
    bool captionRefused = false;  // SetCaption failed once: logged once
    int captionTicks = 0;
    int artworkTicks = 0;
    bool systemMoving = false;      // inside the system's move loop (OnMove)
    bool systemMoveFailed = false;  // the loop did not start once: the drags move the window by hand
    // The row of the progress line and its two times, and Apple's margin on it (WidenScrubberRow).
    winrt::weak_ref<xaml::FrameworkElement> scrubberRow;
    xaml::Thickness scrubberMargin{};
};

Placement& State() {
    static Placement* state = new Placement();
    return *state;
}

void SetFilled(bool filled);  // Ampify's button: the player fills its screen, or is a window again

// The main window hidden while the player takes its place; any thread may show it again (ShowMainWindowAgain).
std::atomic<HWND>& HiddenMain() {
    static std::atomic<HWND> hidden{nullptr};
    return hidden;
}

// Shows Apple's player. Empty on success, otherwise what stopped it.
std::string ShowFullScreenPlayer() {
    rt::Ref statics;
    rt::Activation activation = rt::GetActivationFactory(winrt::to_hstring(amp::kFullScreenPlayerClass).c_str(),
                                                         rt::GuidOf(amp::kIidFullScreenPlayerStatics), statics);
    if (FAILED(activation.result)) return "IFullScreenPlayerStatics refused (another Apple Music version?)";

    rt::Ref instance;
    HRESULT result = rt::CallSlot(statics.Get(), amp::slot::kFullScreenPlayerStaticsInstance, instance.Put());
    if (FAILED(result) || !instance) return "FullScreenPlayer.Instance failed (" + HresultText(result) + ")";
    rt::Ref player;
    if (!rt::Query(instance, rt::GuidOf(amp::kIidFullScreenPlayer), player)) {
        return "IFullScreenPlayer refused (another Apple Music version?)";
    }

    // Apple gives the player its view model at start. Without one, Show is not called: what it would do is unknown.
    rt::Ref viewModel;
    rt::CallSlot(player.Get(), amp::slot::kFullScreenPlayerViewModel, viewModel.Put());
    if (!viewModel) return "the player has no view model yet";

    result = rt::CallSlot(player.Get(), amp::slot::kFullScreenPlayerShow);
    if (FAILED(result)) return "FullScreenPlayer.Show failed (" + HresultText(result) + ")";
    return "";
}

// The rectangle the user sees: without the invisible resize borders of Windows 11.
RECT VisibleRect(HWND window) {
    RECT rect{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) GetWindowRect(window, &rect);
    return rect;
}

std::string RectText(const RECT& rect) {
    return std::to_string(rect.right - rect.left) + "x" + std::to_string(rect.bottom - rect.top) + " at " +
           std::to_string(rect.left) + "," + std::to_string(rect.top);
}

// Places `window` so that its visible rectangle is `target`, whatever its invisible borders are.
void PlaceVisible(HWND window, const RECT& target) {
    for (int pass = 0; pass < 2; pass++) {
        RECT outer{};
        GetWindowRect(window, &outer);
        RECT shown = VisibleRect(window);
        int left = target.left - (shown.left - outer.left);
        int top = target.top - (shown.top - outer.top);
        int width = (target.right - target.left) + (shown.left - outer.left) + (outer.right - shown.right);
        int height = (target.bottom - target.top) + (shown.top - outer.top) + (outer.bottom - shown.bottom);
        SetWindowPos(window, HWND_TOP, left, top, width, height, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    }
}

const char* PresenterName(windowing::AppWindowPresenterKind kind) {
    switch (kind) {
        case windowing::AppWindowPresenterKind::FullScreen: return "full screen";
        case windowing::AppWindowPresenterKind::Overlapped: return "overlapped";
        case windowing::AppWindowPresenterKind::CompactOverlay: return "compact overlay";
        default: return "default";
    }
}

// True when the press landed on something that takes it itself: a button, a slider, a list item, a text field.
bool OnControl(xaml::DependencyObject node, const xaml::DependencyObject& root) {
    namespace primitives = xaml::Controls::Primitives;
    for (int depth = 0; node && node != root && depth < 64; depth++) {
        if (node.try_as<primitives::ButtonBase>() || node.try_as<primitives::RangeBase>() ||
            node.try_as<primitives::SelectorItem>() || node.try_as<primitives::Thumb>() ||
            node.try_as<xaml::Controls::TextBox>()) {
            return true;
        }
        node = xaml::Media::VisualTreeHelper::GetParent(node);
    }
    return false;
}

windowing::AppWindow AppWindowOf(HWND window) {
    return windowing::AppWindow::GetFromWindowId(
        winrt::Microsoft::UI::WindowId{static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(window))});
}

// The rectangles, in the window's client pixels, of what takes a press itself, without going into it: a button, a
// slider, a list row, a text field, or a list that scrolls (the lyrics).
void ControlRects(const xaml::UIElement& root, double scale, std::vector<winrt::Windows::Graphics::RectInt32>& out) {
    namespace primitives = xaml::Controls::Primitives;
    std::vector<xaml::DependencyObject> queue{root};
    for (std::size_t i = 0; i < queue.size() && i < static_cast<std::size_t>(kSearchLimit); i++) {
        auto element = queue[i].try_as<xaml::FrameworkElement>();
        if (element && (element.Visibility() != xaml::Visibility::Visible || element.ActualWidth() <= 0)) continue;
        auto scroller = queue[i].try_as<xaml::Controls::ScrollViewer>();
        bool takes = queue[i].try_as<primitives::ButtonBase>() || queue[i].try_as<primitives::RangeBase>() ||
                     queue[i].try_as<primitives::SelectorItem>() || queue[i].try_as<xaml::Controls::TextBox>() ||
                     (scroller && scroller.ScrollableHeight() > 0);
        if (element && takes && element != root) {
            auto box = element.TransformToVisual(root).TransformBounds(
                {0, 0, static_cast<float>(element.ActualWidth()), static_cast<float>(element.ActualHeight())});
            out.push_back({static_cast<int32_t>(std::floor(box.X * scale)), static_cast<int32_t>(std::floor(box.Y * scale)),
                           static_cast<int32_t>(std::ceil(box.Width * scale)), static_cast<int32_t>(std::ceil(box.Height * scale))});
            continue;
        }
        int count = xaml::Media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(xaml::Media::VisualTreeHelper::GetChild(queue[i], child));
    }
}

// What is open over the player (a dialog, such as an extension's popup, a flyout, a menu) passes through whole: under
// the caption, dragging a dialog's slider moved the window.
void PopupRects(const xaml::UIElement& root, double scale, std::vector<winrt::Windows::Graphics::RectInt32>& out) {
    for (const auto& popup : xaml::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root.XamlRoot())) {
        auto child = popup.Child().try_as<xaml::FrameworkElement>();
        if (!child || child.Visibility() != xaml::Visibility::Visible || child.ActualWidth() <= 0) continue;
        auto box = child.TransformToVisual(nullptr).TransformBounds(
            {0, 0, static_cast<float>(child.ActualWidth()), static_cast<float>(child.ActualHeight())});
        out.push_back({static_cast<int32_t>(std::floor(box.X * scale)), static_cast<int32_t>(std::floor(box.Y * scale)),
                       static_cast<int32_t>(std::ceil(box.Width * scale)), static_cast<int32_t>(std::ceil(box.Height * scale))});
    }
}

// The player's background is a caption for Windows, its controls pass through: a drag from it is the window's own, so
// Windows' snap layouts and PowerToys FancyZones see it, and it ends on the release. Ampify's moves never could: a move
// loop started from a press XAML had taken left the window stuck to the pointer until the next click. Laid out
// again as the player's layout changes.
void SetCaption(const xaml::Window& player, Placement& state) {
    using winrt::Microsoft::UI::Input::InputNonClientPointerSource;
    using winrt::Microsoft::UI::Input::NonClientRegionKind;
    try {
        auto root = player.Content().try_as<xaml::UIElement>();
        auto xamlRoot = root ? root.XamlRoot() : nullptr;
        if (!xamlRoot) return;
        double scale = xamlRoot.RasterizationScale();
        winrt::Windows::Graphics::SizeInt32 size = player.AppWindow().ClientSize();
        std::vector<winrt::Windows::Graphics::RectInt32> controls;
        ControlRects(root, scale, controls);
        PopupRects(root, scale, controls);
        auto source = InputNonClientPointerSource::GetForWindowId(player.AppWindow().Id());
        source.SetRegionRects(NonClientRegionKind::Caption, {{0, 0, size.Width, size.Height}});
        source.SetRegionRects(NonClientRegionKind::Passthrough, controls);
        if (!state.captionSet) {
            state.journal->Write("Apple player: its background is a caption for Windows, " +
                                 std::to_string(controls.size()) + " control(s) pass through");
        }
        state.captionSet = true;
    } catch (const winrt::hresult_error& error) {
        if (!state.captionRefused) state.journal->Write("Apple player: no caption regions (" + HresultText(error.code()) + ")");
        state.captionRefused = true;
    }
}

void ClearCaption(const xaml::Window& player, Placement& state) {
    if (!state.captionSet || !player) return;
    state.captionSet = false;
    try {
        winrt::Microsoft::UI::Input::InputNonClientPointerSource::GetForWindowId(player.AppWindow().Id()).ClearAllRegionRects();
    } catch (const winrt::hresult_error& error) {
        state.journal->Write("Apple player: its caption regions not cleared (" + HresultText(error.code()) + ")");
    }
}

// Ampify's handlers act only on the window Ampify made: Apple's own full screen keeps its behaviour.
bool Windowed(HWND window) {
    windowing::AppWindow app = AppWindowOf(window);
    return app && app.Presenter().Kind() == windowing::AppWindowPresenterKind::Overlapped;
}

// A press that no control takes (the background, the artwork, the titles) arms a drag. Apple's page marks presses
// handled, so the handler sees handled ones too and leaves the controls alone itself.
void OnPress(HWND window, const xaml::UIElement& root, xaml::Input::PointerRoutedEventArgs const& args) {
    Placement& state = State();
    state.dragArmed = false;
    state.dragging = false;  // a system move loop ends without a release reaching XAML
    auto point = args.GetCurrentPoint(root);
    if (!point.Properties().IsLeftButtonPressed() || !Windowed(window)) return;
    auto source = args.OriginalSource().try_as<xaml::DependencyObject>();
    bool control = OnControl(source, root);
    if (state.pressReports < kPressReports) {
        state.pressReports++;
        std::string what = source ? winrt::to_string(winrt::get_class_name(source)) : "nothing";
        state.journal->Write("Apple player: press on " + what + (control ? ", left to the control" : ", can move the window"));
    }
    state.dragArmed = !control;
    RECT outer{};
    GetWindowRect(window, &outer);
    GetCursorPos(&state.pressCursor);
    state.windowOrigin = {outer.left, outer.top};
}

void OnRelease(const xaml::UIElement& root) {
    Placement& state = State();
    state.dragArmed = false;
    if (std::exchange(state.dragging, false)) root.ReleasePointerCaptures();
}

// Past a few pixels with the button down, the window moves as from a title bar; a plain click never gets here and
// reaches Apple's own handlers. The system's move loop first: Windows' snap layouts and PowerToys FancyZones only see a
// window moved by it. A press on a caption, sent while the button is down, so the loop ends on the release: SC_MOVE
// (WM_SYSCOMMAND) moved the window as from its menu, stuck to the pointer until the next click, and posted
// rather than sent, a message ran only once the button was up. A return with the button still down means no loop
// started (a posted press did not on the bench), and Ampify moves the window itself from then on.
void OnMove(HWND window, const xaml::UIElement& root, xaml::Input::PointerRoutedEventArgs const& args) {
    Placement& state = State();
    if (!state.dragArmed || state.systemMoving || state.captionSet) return;  // with a caption, Windows moves it
    if (!args.GetCurrentPoint(root).Properties().IsLeftButtonPressed()) {
        OnRelease(root);
        return;
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    int dx = cursor.x - state.pressCursor.x, dy = cursor.y - state.pressCursor.y;
    if (!state.dragging) {
        if (dx * dx + dy * dy < kDragStart * kDragStart) return;
        state.dragging = true;
        if (!state.systemMoveFailed) {
            args.Handled(true);
            root.ReleasePointerCaptures();
            ReleaseCapture();
            state.systemMoving = true;
            SendMessageW(window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(cursor.x, cursor.y));
            state.systemMoving = false;
            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0) {
                if (state.dragReports++ < kPressReports) state.journal->Write("Apple player: moved by Windows' move loop");
                state.dragging = false;
                state.dragArmed = false;
                return;
            }
            state.systemMoveFailed = true;
            state.journal->Write("Apple player: the system's move loop did not start, the window follows the pointer");
        }
        root.CapturePointer(args.Pointer());  // the moves keep coming while the window slides under the pointer
        if (state.dragReports++ < kPressReports) state.journal->Write("Apple player: the window follows a drag");
    }
    SetWindowPos(window, nullptr, state.windowOrigin.x + dx, state.windowOrigin.y + dy, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    args.Handled(true);
}

xaml::FrameworkElement FindNamed(const xaml::UIElement& root, std::initializer_list<std::wstring_view> names) {
    ampify::ActivityScope activity("full-screen player tree search");
    std::vector<xaml::DependencyObject> queue{root};
    for (std::size_t i = 0; i < queue.size() && i < static_cast<std::size_t>(kSearchLimit); i++) {
        if (auto element = queue[i].try_as<xaml::FrameworkElement>()) {
            for (std::wstring_view name : names) {
                if (element.Name() == name) return element;
            }
        }
        int count = xaml::Media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(xaml::Media::VisualTreeHelper::GetChild(queue[i], child));
    }
    return nullptr;
}

// Escape closes the player with Apple's own close button, so Apple Music knows it is closed and can show it again.
// True when it did.
bool OnEscape(const xaml::UIElement& root) {
    Journal& journal = *State().journal;
    xaml::FrameworkElement button = FindNamed(root, {L"CloseFullScreenButton", L"FullScreenCloseButton"});
    auto peer = button ? xaml::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(button) : nullptr;
    auto pattern = peer ? peer.GetPattern(xaml::Automation::Peers::PatternInterface::Invoke) : nullptr;
    if (auto invoke = pattern.try_as<xaml::Automation::Provider::IInvokeProvider>()) {
        invoke.Invoke();
        journal.Write("Apple player: closed with Escape, through Apple's close button");
        return true;
    }
    journal.Write("Apple player: Escape pressed, but Apple's close button was not found");
    return false;
}

void HookInput(const xaml::Window& player, HWND window) {
    auto root = player.Content().try_as<xaml::UIElement>();
    if (!root) {
        State().journal->Write("Apple player: its window has no content yet, no drag nor Escape");
        return;
    }
    if (State().hookedRoot.get() == root) return;
    auto weakRoot = winrt::make_weak(root);
    auto onPress = [window, weakRoot](auto const&, xaml::Input::PointerRoutedEventArgs const& args) noexcept {
        try {
            if (auto element = weakRoot.get()) OnPress(window, element, args);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    auto onMove = [window, weakRoot](auto const&, xaml::Input::PointerRoutedEventArgs const& args) noexcept {
        try {
            if (auto element = weakRoot.get()) OnMove(window, element, args);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    auto onRelease = [weakRoot](auto const&, xaml::Input::PointerRoutedEventArgs const&) noexcept {
        try {
            if (auto element = weakRoot.get()) OnRelease(element);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    auto onKey = [window, weakRoot](auto const&, xaml::Input::KeyRoutedEventArgs const& args) noexcept {
        try {
            auto element = weakRoot.get();
            if (!element || args.Key() != winrt::Windows::System::VirtualKey::Escape || args.KeyStatus().WasKeyDown) return;
            if (Windowed(window) && OnEscape(element)) args.Handled(true);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    // Escape steps back, from the full screen to the window, then closes. Before Apple's own handling, which closes.
    auto onPreviewKey = [](auto const&, xaml::Input::KeyRoutedEventArgs const& args) noexcept {
        try {
            if (args.Key() != winrt::Windows::System::VirtualKey::Escape || args.KeyStatus().WasKeyDown) return;
            if (!State().filled) return;
            SetFilled(false);
            args.Handled(true);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    root.PreviewKeyDown(onPreviewKey);
    root.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(xaml::Input::PointerEventHandler(onPress)), true);
    root.AddHandler(xaml::UIElement::PointerMovedEvent(), winrt::box_value(xaml::Input::PointerEventHandler(onMove)), true);
    // Not PointerCaptureLost: taking the capture from Apple's element raises it, and would end the drag at once.
    root.AddHandler(xaml::UIElement::PointerReleasedEvent(), winrt::box_value(xaml::Input::PointerEventHandler(onRelease)), true);
    root.AddHandler(xaml::UIElement::KeyDownEvent(), winrt::box_value(xaml::Input::KeyEventHandler(onKey)), true);
    State().hookedRoot = weakRoot;
}

// The rectangle of `window`'s monitor: all of it, or the part above the taskbar.
RECT MonitorRect(HWND window, bool workArea) {
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor);
    return workArea ? monitor.rcWork : monitor.rcMonitor;
}

// Where the player goes: the main window's visible rectangle, or its monitor's work area when it is minimized.
// Kept inside the work area: a main window reaching under the taskbar (moved down at each opening, as Windows cascades
// new windows) put the player's buttons under it.
RECT TargetRect(HWND main) {
    const RECT work = MonitorRect(main, true);
    if (!IsWindow(main) || IsIconic(main)) return work;
    RECT target = VisibleRect(main);
    const LONG width = std::min(target.right - target.left, work.right - work.left);
    const LONG height = std::min(target.bottom - target.top, work.bottom - work.top);
    target.left = std::clamp(target.left, work.left, work.right - width);
    target.top = std::clamp(target.top, work.top, work.bottom - height);
    target.right = target.left + width;
    target.bottom = target.top + height;
    return target;
}

const char* ModeName(uirender::PlayerMode mode) {
    switch (mode) {
        case uirender::PlayerMode::Screen: return "whole screen";
        case uirender::PlayerMode::Window: return "over the main window";
        case uirender::PlayerMode::Replace: return "in place of the main window";
    }
    return "?";
}

// A window gets the system's frame and corners back (a region and a frameless look were set by Ampify before 1.4.1).
void SetScreenFrame(HWND window) {
    SetWindowRgn(window, nullptr, TRUE);
    DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DEFAULT;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    COLORREF border = DWMWA_COLOR_DEFAULT;
    DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &border, sizeof(border));
}

// Apple's shrink button turns its player into the mini player. Laid out by Ampify, the player stands for the Apple
// Music window: shrinking it left only the mini player in a corner, so the button goes and its close button
// (or Escape) brings Apple Music back. Apple's own full screen keeps it.
void ShowShrinkButton(const xaml::UIElement& root, bool shown) {
    if (!root) return;
    xaml::FrameworkElement shrink = FindNamed(root, {L"ExitFullScreenButton"});
    xaml::Visibility wanted = shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (!shrink || shrink.Visibility() == wanted) return;
    shrink.Visibility(wanted);
    if (!shown) State().journal->Write("Apple player: its shrink button hidden, its close button brings Apple Music back");
}

// Apple stretches the artwork's box over its whole area and fits the square image in its middle: in a window wider or
// taller than a screen, the box's outline framed two grey bands beside the image. Centred, the box is the image's size.
void HugArtwork(const xaml::UIElement& root) {
    if (!root) return;
    xaml::FrameworkElement artwork = FindNamed(root, {L"ActualArtwork"});
    if (!artwork || artwork.HorizontalAlignment() == xaml::HorizontalAlignment::Center) return;
    artwork.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    artwork.VerticalAlignment(xaml::VerticalAlignment::Center);
}

// Apple gives the progress line's row a quarter of the window's width: in a narrow window the line shrank to a dot
// between its two times, and the Lossless badge above it was cut to its first letters. The row reaches past its column,
// evenly, to the width Apple gives it at its usual size, never closer than a margin to the window's edges.
void WidenScrubberRow(Placement& state, const xaml::UIElement& root) {
    constexpr double kRowWidth = 260;  // Apple's at 1352 pixels wide, 125 %
    constexpr double kEdgeRoom = 48;
    if (!root) return;
    xaml::FrameworkElement row = state.scrubberRow.get();
    if (!row || !row.XamlRoot()) {
        xaml::FrameworkElement scrubber = FindNamed(root, {L"Scrubber"});
        row = scrubber ? xaml::Media::VisualTreeHelper::GetParent(scrubber).try_as<xaml::FrameworkElement>() : nullptr;
        if (!row) return;
        state.scrubberRow = winrt::make_weak(row);
        state.scrubberMargin = row.Margin();
    }
    xaml::Thickness margin = row.Margin();
    const xaml::Thickness& apple = state.scrubberMargin;
    double slot = row.ActualWidth() + margin.Left + margin.Right - apple.Left - apple.Right;
    double wanted = std::min(kRowWidth, static_cast<double>(root.ActualSize().x) - 2 * kEdgeRoom);
    double reach = std::max(0.0, wanted - slot) / 2;
    if (slot <= 0 || (std::abs(margin.Left - (apple.Left - reach)) < 0.5 && std::abs(margin.Right - (apple.Right - reach)) < 0.5)) {
        return;
    }
    row.Margin({apple.Left - reach, margin.Top, apple.Right - reach, margin.Bottom});
}


// The player as a window with a border that resizes and moves, or filling its whole screen with WinUI's full-screen
// presenter: a window that only covered the screen left the taskbar over its bottom. Its button follows.
void Frame(const xaml::Window& player, Placement& state, const RECT& target) {
    HWND hwnd = WindowHandle(player);
    windowing::AppWindow window = player.AppWindow();
    if (state.filled) {
        ClearCaption(player, state);
        SetScreenFrame(hwnd);
        window.SetPresenter(windowing::AppWindowPresenterKind::FullScreen);
        ShowFillButton(player.Content().try_as<xaml::UIElement>(), true, [] { SetFilled(!State().filled); });
        return;
    }
    if (window.Presenter().Kind() != windowing::AppWindowPresenterKind::Overlapped) {
        window.SetPresenter(windowing::OverlappedPresenter::Create());
    }
    auto presenter = window.Presenter().try_as<windowing::OverlappedPresenter>();
    if (presenter) {
        if (presenter.State() == windowing::OverlappedPresenterState::Maximized) presenter.Restore();
        presenter.SetBorderAndTitleBar(true, false);
        presenter.IsResizable(true);
    }
    SetScreenFrame(hwnd);
    PlaceVisible(hwnd, target);
    SetCaption(player, state);
    ShowFillButton(player.Content().try_as<xaml::UIElement>(), false, [] { SetFilled(!State().filled); });
}

// Ampify's button, or Escape on the way back: the screen it is on, then where it was as a window.
void SetFilled(bool filled) {
    Placement& state = State();
    xaml::Window player = AppWindowOf(WindowRole::Player);
    if (!state.laid || !player || state.filled == filled) return;
    HWND hwnd = WindowHandle(player);
    if (filled) {
        state.windowZoomed = IsZoomed(hwnd) != FALSE;
        if (!state.windowZoomed) state.windowRect = VisibleRect(hwnd);
    }
    state.filled = filled;
    Frame(player, state, state.windowRect);
    auto presenter = player.AppWindow().Presenter().try_as<windowing::OverlappedPresenter>();
    if (!filled && state.windowZoomed && presenter) presenter.Maximize();
    state.journal->Write(filled ? "Apple player: fills its screen, " + RectText(VisibleRect(hwnd))
                                : "Apple player: a window again, " + RectText(VisibleRect(hwnd)));
}

// Apple shows its player with the FullScreen presenter, which puts its own style back on every change: an overlapped
// presenter is what keeps the window where Ampify puts it, over or in place of the main window, with a border.
void Lay(const xaml::Window& player, const windowing::AppWindow& window, Placement& state) {
    std::string before = PresenterName(window.Presenter().Kind());
    window.SetPresenter(windowing::OverlappedPresenter::Create());
    HWND hwnd = WindowHandle(player);
    state.filled = false;
    Frame(player, state, TargetRect(state.main));
    state.laidRect = VisibleRect(hwnd);  // taken again once it settles (Step)
    state.windowRect = state.laidRect;
    HookInput(player, hwnd);
    ShowShrinkButton(player.Content().try_as<xaml::UIElement>(), false);
    HugArtwork(player.Content().try_as<xaml::UIElement>());
    SharpenPlayerArtwork(player.Content().try_as<xaml::UIElement>(), *state.journal);
    if (uirender::PlayerReplacesMain(state.mode, IsWindowVisible(state.main) != FALSE, IsIconic(state.main) != FALSE)) {
        state.mainWasZoomed = IsZoomed(state.main) != FALSE;
        ShowWindow(state.main, SW_HIDE);
        HiddenMain() = state.main;
    }
    bool leftMinimized = state.mode == uirender::PlayerMode::Replace && IsIconic(state.main);
    state.journal->Write("Apple player: laid " + std::string(ModeName(state.mode)) + " (" + before +
                         " presenter before), " + RectText(VisibleRect(hwnd)) +
                         (leftMinimized ? ", the main window left minimized (mini player)" : ""));
}

// Whether Apple Music took the window back after the change: logged once, a second later (the bench reads it).
void Report(Journal& journal) {
    xaml::Window player = AppWindowOf(WindowRole::Player);
    windowing::AppWindow window = player ? player.AppWindow() : nullptr;
    if (!window) {
        journal.Write("Apple player: a second later, its window is gone");
        return;
    }
    HWND hwnd = WindowHandle(player);
    RECT cut{};
    bool region = GetWindowRgnBox(hwnd, &cut) != ERROR;
    journal.Write("Apple player: a second later, " + std::string(window.IsVisible() ? "shown" : "hidden") + ", " +
                  PresenterName(window.Presenter().Kind()) + " presenter, " +
                  (region ? "frame cut, " : "") + RectText(VisibleRect(hwnd)));
}

// The player closed: the main window the player replaced comes back where the player was, so the two read as one.
void OnClosed(Placement& state) {
    state.timer.Stop();
    state.laid = false;
    ReleaseLyricsWindow();
    HWND main = HiddenMain().exchange(nullptr);
    if (!main) {
        state.journal->Write("Apple player: closed");
        return;
    }
    // A player moved, snapped or resized hands its place to the main window, even one that was maximized.
    bool unmoved = EqualRect(&state.lastRect, &state.laidRect) != FALSE;
    bool placed = false;
    if (state.playerZoomed || (state.mainWasZoomed && unmoved)) {
        ShowWindow(main, SW_SHOWMAXIMIZED);
    } else {
        ShowWindow(main, SW_SHOWNOACTIVATE);
        if (state.mainWasZoomed) ShowWindow(main, SW_RESTORE);
        placed = state.lastRect.right > state.lastRect.left;
        if (placed) PlaceVisible(main, state.lastRect);
    }
    SetForegroundWindow(main);
    state.journal->Write("Apple player: closed, the main window is back at " + RectText(VisibleRect(main)) +
                         (placed ? ", the player was at " + RectText(state.lastRect) : std::string()));
    if (!placed) return;
    // Moved to a screen of another scale, the window takes the new scale after this call, and grows or shrinks by its
    // ratio (too wide on a second screen): it is put back a few times while it settles.
    state.settleMain = main;
    state.settleTicks = kSettleTicks;
    state.timer.Start();
}

// While the main window settles after a close: back where the player was, as long as something else moves it.
void Settle(Placement& state) {
    RECT now = VisibleRect(state.settleMain);
    if (!EqualRect(&now, &state.lastRect)) {
        PlaceVisible(state.settleMain, state.lastRect);
        state.journal->Write("Apple player: the main window had become " + RectText(now) + ", put back at " +
                             RectText(VisibleRect(state.settleMain)));
    }
    if (--state.settleTicks > 0) return;
    state.settleMain = nullptr;
    state.timer.Stop();
}

// Never destroyed: Apple Music may still show a window while it exits.
std::function<void()>& OpenedListener() {
    static auto* listener = new std::function<void()>();
    return *listener;
}

// One tick: first wait for Apple's window and its FullScreen presenter, lay it out, then follow it until it closes.
void Step(Placement& state) {
    if (state.settleTicks > 0) return Settle(state);
    xaml::Window player = AppWindowOf(WindowRole::Player);
    windowing::AppWindow window = player ? player.AppWindow() : nullptr;
    bool visible = window && window.IsVisible();
    if (state.laid) {
        if (!visible) return OnClosed(state);
        HWND hwnd = WindowHandle(player);
        state.lastRect = state.filled ? state.windowRect : VisibleRect(hwnd);  // the main window comes back as a window
        state.playerZoomed = state.filled ? state.windowZoomed : IsZoomed(hwnd) != FALSE;
        WidenScrubberRow(state, player.Content().try_as<xaml::UIElement>());
        FollowLyricsWindow(player.Content().try_as<xaml::UIElement>());
        if (++state.artworkTicks % kArtworkEvery == 0) {
            SharpenPlayerArtwork(player.Content().try_as<xaml::UIElement>(), *state.journal);  // built once a song plays
        }
        bool caption = !state.filled && !state.captionRefused;
        if (caption && ++state.captionTicks % kCaptionEvery == 0) SetCaption(player, state);  // follows the layout
        if (state.reportPending && std::chrono::steady_clock::now() >= state.reportAt) {
            state.reportPending = false;
            HookInput(player, hwnd);  // a second chance when the content came late
            AddPlayerControls(player.Content(), state.mainRoot.get(), *state.journal);
            ShowShrinkButton(player.Content().try_as<xaml::UIElement>(), false);
            ShowFillButton(player.Content().try_as<xaml::UIElement>(), state.filled, [] { SetFilled(!State().filled); });
            HugArtwork(player.Content().try_as<xaml::UIElement>());
            state.laidRect = VisibleRect(hwnd);  // settled: a later change is the person's
            Report(*state.journal);
            // Which engine themes it: the main window's walks it on this thread only (mini_player_theme.cpp otherwise).
            auto content = player.Content();
            state.journal->Write("Apple player: on the main interface thread, content " +
                                 (content ? winrt::to_string(winrt::get_class_name(content)) : std::string("none")));
            // Whether a theme's fade of the buttons (minimal-fullscreen) reached them, and what Apple left there.
            // Journal only: an element leaving the tree here must not stop the watch (OnTick stops it on a throw).
            try {
            auto row = content ? FindNamed(content, {L"TransportGrid"}) : nullptr;
            if (row && row.XamlRoot()) {
                auto parent = xaml::Media::VisualTreeHelper::GetParent(row);
                auto box = row.TransformToVisual(nullptr).TransformBounds(
                    {0, 0, static_cast<float>(row.ActualWidth()), static_cast<float>(row.ActualHeight())});
                auto panel = row.try_as<xaml::Controls::Panel>();
                std::string children;
                for (int i = 0; i < xaml::Media::VisualTreeHelper::GetChildrenCount(row); i++) {
                    auto child = xaml::Media::VisualTreeHelper::GetChild(row, i).try_as<xaml::UIElement>();
                    if (child) children += " " + std::to_string(child.Opacity()).substr(0, 4);
                }
                bool focusIn = false;
                auto focused = xaml::Input::FocusManager::GetFocusedElement(row.XamlRoot()).try_as<xaml::DependencyObject>();
                for (auto at = focused; at && !focusIn; at = xaml::Media::VisualTreeHelper::GetParent(at)) focusIn = at == row;
                if (focusIn) children += ", the keyboard focus in it";
                state.journal->Write("Apple player: TransportGrid opacity " + std::to_string(row.Opacity()).substr(0, 4) +
                                     (row.OpacityTransition() ? ", with a transition" : "") + ", parent " +
                                     (parent ? winrt::to_string(winrt::get_class_name(parent)) : std::string("none")) +
                                     ", at " + std::to_string(std::lround(box.X)) + "," +
                                     std::to_string(std::lround(box.Y)) + " " + std::to_string(std::lround(box.Width)) +
                                     "x" + std::to_string(std::lround(box.Height)) +
                                     (panel && panel.Background() ? ", a background (takes the pointer)" : "") +
                                     ", children's opacity" + (children.empty() ? " none" : children));
            }
            } catch (...) {
                // The line is left out; the player is still followed.
            }
        }
        return;
    }
    // Apple gives a new window the FullScreen presenter after showing it; a window Ampify laid out before keeps
    // Ampify's presenter when it shows again, so it is ready as soon as it shows.
    bool fullScreen = visible && window.Presenter().Kind() == windowing::AppWindowPresenterKind::FullScreen;
    if (visible && !fullScreen) state.overlappedTicks++;
    bool ready = visible && (state.everLaid || fullScreen || state.overlappedTicks >= kOverlappedTicks);
    if (!ready && ++state.ticks < kPollTicks) return;
    if (!ready) {
        state.timer.Stop();
        state.journal->Write(window ? "Apple player: its window was not shown within 3 s (" +
                                          std::string(PresenterName(window.Presenter().Kind())) +
                                          " presenter), left as it is"
                                    : "Apple player: shown, but Apple Music gave no FullScreenPlayerWindow, left as it is");
        return;
    }
    if (!fullScreen && !state.everLaid) {
        state.journal->Write("Apple player: Apple showed it as a " + std::string(PresenterName(window.Presenter().Kind())) +
                             " window, " + RectText(VisibleRect(WindowHandle(player))) + ", taken as it is");
    }
    if (OpenedListener()) OpenedListener()();
    AddPlayerControls(player.Content(), state.mainRoot.get(), *state.journal);
    HugArtwork(player.Content().try_as<xaml::UIElement>());
    SharpenPlayerArtwork(player.Content().try_as<xaml::UIElement>(), *state.journal);
    if (state.mode == uirender::PlayerMode::Screen) {
        state.timer.Stop();
        if (window.Presenter().Kind() != windowing::AppWindowPresenterKind::FullScreen) {
            ClearCaption(player, state);
            window.SetPresenter(windowing::AppWindowPresenterKind::FullScreen);  // Ampify's from an earlier opening
            SetScreenFrame(WindowHandle(player));
            ShowShrinkButton(player.Content().try_as<xaml::UIElement>(), true);
            RemoveFillButton(player.Content().try_as<xaml::UIElement>());
        }
        state.journal->Write("Apple player: left on the whole screen, as Apple shows it (setting)");
        return;
    }
    Lay(player, window, state);
    state.laid = true;
    state.everLaid = true;
    state.reportPending = true;
    state.reportAt = std::chrono::steady_clock::now() + kReportDelay;
    state.timer.Interval(kWatchStep);
}

// Laid out, the player is followed whatever one tick meets (an element leaving the tree): only its close brings back
// the main window it replaced.
void OnTickFailed(Placement& state, const std::string& why) {
    if (!state.laid) {
        state.timer.Stop();
        state.journal->Write("Apple player: its window could not be made a window" + why);
    } else if (!std::exchange(state.followFailed, true)) {
        state.journal->Write("Apple player: a look at its window failed, still followed" + why);
    }
}

void OnTick() noexcept {
    Placement& state = State();
    try {
        Step(state);
    } catch (const winrt::hresult_error& error) {
        OnTickFailed(state, " (" + HresultText(error.code().value) + ")");
    } catch (...) {
        OnTickFailed(state, "");
    }
}

// Whether the player is waited for or followed. The timer also runs for a second after a close, while the main window
// settles: a player opened then is laid out as any other.
bool Following() {
    const Placement& state = State();
    return state.timer && state.timer.IsRunning() && state.settleTicks == 0;
}

// Starts waiting for the player's window on the main window's thread, unless a wait or a watch already runs.
void Watch(const xaml::Window& mainWindow, Journal& journal, uirender::PlayerMode mode) {
    Placement& state = State();
    state.mode = mode;
    if (Following()) return;
    state.settleTicks = 0;  // opened again while the main window settled: the player comes first
    state.main = WindowHandle(mainWindow);
    state.mainRoot = winrt::make_weak(mainWindow.Content());
    state.journal = &journal;
    state.ticks = 0;
    state.overlappedTicks = 0;
    state.laid = false;
    state.followFailed = false;
    state.reportPending = false;
    if (!state.timer) {
        state.timer = mainWindow.DispatcherQueue().CreateTimer();
        state.timer.IsRepeating(true);
        OnUiTick(state.timer, [](auto const&, auto const&) noexcept { OnTick(); });
    }
    state.timer.Interval(kPollStep);
    state.timer.Start();
}

}  // namespace

void SetApplePlayerListener(std::function<void()> opened) { OpenedListener() = std::move(opened); }

void OpenApplePlayer(const xaml::Window& mainWindow, Journal& journal, uirender::PlayerMode mode) noexcept {
    try {
        if (!mainWindow) {
            journal.Write("Apple player: the main window is not available");
            return;
        }
        if (Following()) {
            journal.Write("Apple player: already open or being opened, request ignored");
            return;
        }
        std::string failure = ShowFullScreenPlayer();
        if (!failure.empty()) {
            journal.Write("Apple player: not opened, " + failure);
            return;
        }
        journal.Write("Apple player: Apple's full-screen player shown");
        Watch(mainWindow, journal, mode);
    } catch (const winrt::hresult_error& error) {
        journal.Write("Apple player: not opened (" + HresultText(error.code().value) + ")");
    } catch (...) {
        journal.Write("Apple player: not opened (unknown exception)");
    }
}

void FollowApplePlayer(const xaml::Window& mainWindow, Journal& journal, uirender::PlayerMode mode) noexcept {
    try {
        State().mode = mode;
        if (!mainWindow || Following()) return;
        if (mode == uirender::PlayerMode::Screen && !State().everLaid) return;  // Apple's own way, nothing to undo
        xaml::Window player = AppWindowOf(WindowRole::Player);
        windowing::AppWindow window = player ? player.AppWindow() : nullptr;
        // Shown and not laid out (the timer is idle): whatever presenter Apple gave it, Step waits for it to settle.
        if (!window || !window.IsVisible()) return;
        journal.Write("Apple player: opened by Apple Music itself");
        Watch(mainWindow, journal, mode);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

void ShowMainWindowAgain() noexcept {
    if (HWND main = HiddenMain().exchange(nullptr)) ShowWindow(main, SW_SHOW);
}

}  // namespace ampify::win

#endif
