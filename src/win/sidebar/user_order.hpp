#pragma once

// The order of the sidebar's entries, of the entries Ampify adds under them and of the buttons at the right of the
// playback bar, chosen on Ampify's settings page. The sidebar keeps its order through sidebar.json, which the theme
// engine applies (`order`); the added entries and the buttons through apple.order.sidebarEntries and
// apple.order.playbar, which this keeps in place in the main window (core/ui/user_order.hpp).

#if defined(AMPIFY_WITH_XAML)

#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>

namespace ampify::win {

// An entry as the settings page shows it: its key (what the order is written with), what it says, and where its icon
// comes from: the entry itself, or Apple's model of a playlist, which the sidebar draws only once in sight.
struct OrderEntry {
    std::string key;
    std::string label;
    winrt::Microsoft::UI::Xaml::FrameworkElement element{nullptr};
    winrt::Windows::Foundation::IInspectable playlist{nullptr};
    std::string symbol;  // the playlist's icon when it has one instead of a cover: a character of Apple's font
};

// The top-level entries of the sidebar, as they stand now. Key: the x:Name, else Apple's AutomationId.
std::vector<OrderEntry> SidebarEntries() noexcept;

// The children of the panel at the right of the playback bar, as they stand now. Key: the x:Name (an Ampify button
// without its control number, which changes as elements load), else the type.
std::vector<OrderEntry> PlaybarEntries() noexcept;

// The entries Ampify, its apps and the extensions add under the sidebar's own, as they stand now. Key: AMPIFY_ and
// the element that added the entry.
std::vector<OrderEntry> SidebarAddedEntries() noexcept;

// apple.order.playbar and apple.order.sidebarEntries, from the settings (apple_tweak.cpp), and the passes that keep
// them in the main window. With no order, a pass puts back the one the children had, if it had moved them.
void SetPlaybarOrder(std::vector<std::string> keys) noexcept;
void KeepPlaybarOrder() noexcept;
// `act` runs each time KeepPlaybarOrder moved a button: the bar keeps its size, so nothing else tells it.
void OnPlaybarMoved(std::function<void()> act);
void SetSidebarAddedOrder(std::vector<std::string> keys) noexcept;
void KeepSidebarAddedOrder() noexcept;

// The order Apple gave its sidebar and its buttons before anything moved them, by key; empty while nothing moved.
// "Apple's order" on the settings page shows it again without a restart.
void NoteSidebarOrder(const std::vector<std::string>& keys) noexcept;  // the theme engine, before its first move
std::vector<std::string> AppleSidebarOrder() noexcept;
std::vector<std::string> ApplePlaybarOrder() noexcept;
std::vector<std::string> FirstSidebarAddedOrder() noexcept;  // the added entries, before an order moved them

}  // namespace ampify::win

#endif
