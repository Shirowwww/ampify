#if defined(AMPIFY_WITH_XAML)

#include "library_status.hpp"
#include "xaml_ending.hpp"

#include "win_common.hpp"
#include "winrt_abi.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "xaml_chrome.hpp"

#include "../core/amp_abi.hpp"
#include "../core/journal.hpp"
#include "../core/ui_watchdog.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace media = winrt::Microsoft::UI::Xaml::Media;

// Rows come into view as a list scrolls: they are looked for more often than the periodic pass of the tweaks.
constexpr auto kScanEvery = std::chrono::milliseconds(700);
constexpr std::size_t kSearchLimit = 20000;

std::atomic<bool> g_wanted{false};

struct Button {
    winrt::weak_ref<xaml::DependencyObject> element;  // Apple's own: a weak reference resolves
    std::int64_t token = 0;                           // the IsHovering callback, taken back when turned off
};

struct State {
    Journal* journal = nullptr;
    xaml::DependencyProperty isHovering{nullptr};
    bool propertyMissing = false;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer{nullptr};
    std::unordered_map<void*, Button> buttons;  // by identity: a row's button is set once, and followed after
    bool told = false;
};

// Never destroyed: XAML objects are released on the interface thread only, never by a static destructor.
State& TheState() {
    static State* state = new State();
    return *state;
}

void* Identity(const xaml::DependencyObject& element) {
    return winrt::get_abi(element.as<winrt::Windows::Foundation::IUnknown>());
}

rt::Ref RefOf(const xaml::DependencyObject& element) {
    return rt::Ref(winrt::detach_abi(element.as<winrt::Windows::Foundation::IUnknown>()));
}

bool Hovering(const xaml::DependencyObject& button, bool* value) {
    rt::Ref aware;
    if (!rt::Query(RefOf(button), rt::GuidOf(amp::kIidHoverGridAware), aware)) return false;
    std::uint8_t hovering = 0;
    if (FAILED(rt::CallSlot(aware, amp::slot::kHoverGridAwareGetIsHovering, &hovering))) return false;
    *value = hovering != 0;
    return true;
}

void SetHovering(const xaml::DependencyObject& button, bool value) {
    rt::Ref aware;
    if (!rt::Query(RefOf(button), rt::GuidOf(amp::kIidHoverGridAware), aware)) return;
    rt::CallSlot(aware, amp::slot::kHoverGridAwarePutIsHovering, static_cast<std::uint8_t>(value ? 1 : 0));
}

// Apple's IsHovering dependency property, to hear the row take it back when the pointer leaves.
xaml::DependencyProperty IsHoveringProperty(State& state) {
    if (state.isHovering || state.propertyMissing) return state.isHovering;
    const winrt::hstring name = winrt::to_hstring(amp::kClassLibraryItemStatusButton);
    rt::Ref statics;
    void* property = nullptr;
    if (!SUCCEEDED(rt::GetActivationFactory(name, rt::GuidOf(amp::kIidLibraryItemStatusButtonStatics), statics).result) ||
        FAILED(rt::CallSlot(statics, amp::slot::kLibraryStatusButtonIsHoveringProperty, &property)) || !property) {
        state.propertyMissing = true;
        if (state.journal) state.journal->Write("Library marks: Apple's IsHovering property was not found");
        return nullptr;
    }
    winrt::attach_abi(state.isHovering, property);
    return state.isHovering;
}

void Follow(State& state, const xaml::DependencyObject& button) {
    bool hovering = false;
    if (!Hovering(button, &hovering)) return;
    if (!hovering) SetHovering(button, true);
    Button followed{winrt::make_weak(button)};
    if (xaml::DependencyProperty property = IsHoveringProperty(state)) {
        followed.token = button.RegisterPropertyChangedCallback(
            property, [](const xaml::DependencyObject& sender, const xaml::DependencyProperty&) noexcept {
                try {
                    bool now = false;
                    if (g_wanted.load() && Hovering(sender, &now) && !now) SetHovering(sender, true);
                } catch (...) {
                    // A callback runs inside Apple Music's XAML frame: nothing may escape it.
                }
            });
    }
    state.buttons.emplace(Identity(button), followed);
}

// Every status button of the main window's rows, those already followed left as they are; the gone ones forgotten.
void Scan(State& state) {
    ampify::ActivityScope activity("library marks search");
    xaml::Window window = AppWindowOf(WindowRole::Main);
    if (!window || !window.Content() || !window.Visible()) return;
    for (auto it = state.buttons.begin(); it != state.buttons.end();) {
        it = it->second.element.get() ? std::next(it) : state.buttons.erase(it);
    }
    const std::size_t before = state.buttons.size();
    const winrt::hstring statusClass = winrt::to_hstring(amp::kClassLibraryItemStatusButton);
    const auto started = std::chrono::steady_clock::now();
    std::vector<xaml::DependencyObject> queue{window.Content()};
    for (std::size_t i = 0; i < queue.size() && queue.size() < kSearchLimit; i++) {
        const xaml::DependencyObject node = queue[i];  // a copy: the pushes below may move the vector
        if (winrt::get_class_name(node) == statusClass) {
            if (!state.buttons.count(Identity(node))) Follow(state, node);
            continue;
        }
        int count = media::VisualTreeHelper::GetChildrenCount(node);
        for (int child = 0; child < count; child++) queue.push_back(media::VisualTreeHelper::GetChild(node, child));
    }
    if (!state.told && state.buttons.size() > before && state.journal) {
        const auto spent = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started);
        state.journal->Write("Library marks: shown on every row (apple.libraryStatus = always), " +
                             std::to_string(state.buttons.size()) + " row(s), " + std::to_string(queue.size()) +
                             " elements looked at in " + std::to_string(spent.count() / 1000.0).substr(0, 5) + " ms");
        state.told = true;
    }
}

void Start(State& state, const xaml::Window& window) {
    state.timer = window.DispatcherQueue().CreateTimer();
    state.timer.Interval(kScanEvery);
    state.timer.Tick([](auto&&, auto&&) noexcept {
        try {
            if (g_wanted.load()) Scan(TheState());
        } catch (...) {
            // A timer runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    state.timer.Start();
}

// Turned off: each row the pointer is not over shows its marks under the pointer again, as Apple does.
void GiveBack(State& state) {
    if (state.timer) state.timer.Stop();
    state.timer = nullptr;
    for (auto& [identity, followed] : state.buttons) {
        auto button = followed.element.get();
        if (!button) continue;
        if (followed.token && state.isHovering) button.UnregisterPropertyChangedCallback(state.isHovering, followed.token);
        SetHovering(button, false);
    }
    state.buttons.clear();
    if (state.journal) state.journal->Write("Library marks: under the pointer again, as Apple shows them");
    state.told = false;
}

}  // namespace

void SetLibraryStatusShown(bool shown) noexcept {
    g_wanted.store(shown);
}

void KeepLibraryStatus(Journal& journal) noexcept {
    try {
        State& state = TheState();
        state.journal = &journal;
        if (!g_wanted.load()) {
            if (state.timer || !state.buttons.empty()) GiveBack(state);
            return;
        }
        if (state.timer) return;
        xaml::Window window = AppWindowOf(WindowRole::Main);
        if (!window) return;
        Start(state, window);
        Scan(state);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
