#include "own_colour.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <chrono>
#include <cmath>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>

#include "../xaml/xaml_ending.hpp"
#include "gradient_brush.hpp"

namespace ampify::win {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace media = winrt::Microsoft::UI::Xaml::Media;

namespace {

// Apple Music clears the colour as a page is left and gives the next page's 70 to 370 ms later: held meanwhile, or the
// window blinked between two pages. A page without one lets it go after that.
constexpr auto kClearedFor = std::chrono::milliseconds(500);

xaml::DependencyProperty BackgroundOf(const xaml::FrameworkElement& element) {
    if (element.try_as<controls::Panel>()) return controls::Panel::BackgroundProperty();
    if (element.try_as<controls::Border>()) return controls::Border::BackgroundProperty();
    return nullptr;
}

winrt::Windows::UI::Color ColourFrom(theme::Argb colour) {
    return {colour.a, colour.r, colour.g, colour.b};
}

// The length of the element's background transition, 0 for none.
double TransitionMs(const xaml::FrameworkElement& element) {
    xaml::BrushTransition transition{nullptr};
    if (auto panel = element.try_as<controls::Panel>()) transition = panel.BackgroundTransition();
    if (auto border = element.try_as<controls::Border>()) transition = border.BackgroundTransition();
    return transition ? std::chrono::duration<double, std::milli>(transition.Duration()).count() : 0;
}

theme::Argb ColourOf(const media::Brush& brush) {
    auto solid = brush.try_as<media::SolidColorBrush>();
    if (!solid) return {0, 0, 0, 0};
    const winrt::Windows::UI::Color colour = solid.Color();
    return {static_cast<std::uint8_t>(std::lround(colour.A * solid.Opacity())), colour.R, colour.G, colour.B};
}

}  // namespace

OwnColours::~OwnColours() {
    for (auto& [id, entry] : m_entries) Stop(entry);
}

void OwnColours::Stop(Entry& entry) noexcept {
    try {
        if (entry.cleared) entry.cleared.Stop();
        if (auto element = entry.element.get()) element.UnregisterPropertyChangedCallback(BackgroundOf(element), entry.token);
    } catch (...) {
        // The element may be torn down already: nothing is left to stop.
    }
}

void OwnColours::Paint(Entry& entry, const xaml::FrameworkElement& element) {
    const std::optional<theme::OwnGradient> gradient = theme::ReadOwnGradient(entry.value);
    const theme::Argb apple = ColourOf(entry.apple);
    theme::Argb colour = theme::ShowOwnColour(apple, gradient ? gradient->from : *theme::ReadOwnColour(entry.value));
    entry.clear = apple.a == 0;
    if (colour.a == 0 && entry.ours) {  // the last colour, faded: eased to a transparent black, a light one went darker first
        colour = entry.shown;
        colour.a = 0;
    }
    const winrt::Windows::UI::Color shown = ColourFrom(colour);
    if (!entry.ours && gradient) {
        entry.ours = SmoothGradientBrush(gradient->line, {shown, static_cast<float>(gradient->fromOffset)},
                                         {ColourFrom(gradient->to), static_cast<float>(gradient->toOffset)}, entry.value.text);
    } else if (!entry.ours || colour != entry.shown) {
        // A new brush, not another colour in this one: the background's transition eases from brush to brush. It eases
        // plain colours only, so a gradient eases its own.
        if (!gradient) entry.ours = media::SolidColorBrush(shown);
        else RecolourSmoothGradient(entry.ours, shown, TransitionMs(element));
    }
    entry.shown = colour;
    element.SetValue(BackgroundOf(element), entry.ours);
    entry.painted(entry.ours);
}

bool OwnColours::Follow(theme::NodeId id, const xaml::DependencyObject& object, const theme::Value& value,
                        std::function<void(const Brush&)> painted) {
    auto element = object.try_as<xaml::FrameworkElement>();
    xaml::DependencyProperty background = element ? BackgroundOf(element) : nullptr;
    if (!background) return false;
    auto known = m_entries.find(id);
    if (known != m_entries.end() && known->second.element.get() != element) {  // an address used again
        Stop(known->second);
        m_entries.erase(known);
        known = m_entries.end();
    }
    if (known == m_entries.end()) {
        Entry entry;
        entry.element = winrt::make_weak(element);
        entry.apple = element.GetValue(background).try_as<media::Brush>();
        std::weak_ptr<bool> alive = m_alive;
        entry.token = element.RegisterPropertyChangedCallback(background, [this, alive, id](auto const&, auto const&) noexcept {
            try {
                if (!alive.expired()) OnChanged(id);
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
        known = m_entries.emplace(id, std::move(entry)).first;
    }
    if (known->second.value != value) known->second.ours = nullptr;
    known->second.value = value;
    known->second.paused = false;
    known->second.painted = std::move(painted);
    Paint(known->second, element);
    return true;
}

void OwnColours::OnChanged(theme::NodeId id) {
    auto known = m_entries.find(id);
    if (known == m_entries.end() || known->second.paused) return;
    Entry& entry = known->second;
    xaml::FrameworkElement element = entry.element.get();
    if (!element) return;
    auto now = element.GetValue(BackgroundOf(element)).try_as<media::Brush>();
    if (now == entry.ours) return;
    entry.apple = now;
    if (ColourOf(now).a > 0 || entry.clear) {
        if (entry.cleared) entry.cleared.Stop();
        Paint(entry, element);
        return;
    }
    element.SetValue(BackgroundOf(element), entry.ours);
    if (!entry.cleared) {
        entry.cleared = element.DispatcherQueue().CreateTimer();
        entry.cleared.Interval(kClearedFor);
        entry.cleared.IsRepeating(false);
        std::weak_ptr<bool> alive = m_alive;
        OnUiTick(entry.cleared, [this, alive, id](auto const&, auto const&) noexcept {
            try {
                if (alive.expired()) return;
                auto held = m_entries.find(id);
                if (held == m_entries.end() || held->second.paused) return;
                if (auto still = held->second.element.get()) Paint(held->second, still);
            } catch (...) {
                // As above.
            }
        });
    }
    entry.cleared.Start();
}

void OwnColours::Pause(theme::NodeId id) noexcept {
    auto known = m_entries.find(id);
    if (known == m_entries.end()) return;
    known->second.paused = true;
    try {
        if (known->second.cleared) known->second.cleared.Stop();
    } catch (...) {
        // The timer's own handler looks at `paused` too.
    }
}

bool OwnColours::Drop(theme::NodeId id, Brush& apple) {
    auto known = m_entries.find(id);
    if (known == m_entries.end()) return false;
    apple = known->second.apple;
    Stop(known->second);
    m_entries.erase(known);
    return true;
}

void OwnColours::Sweep() noexcept {
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it->second.element.get()) {
            ++it;
            continue;
        }
        Stop(it->second);
        it = m_entries.erase(it);
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
