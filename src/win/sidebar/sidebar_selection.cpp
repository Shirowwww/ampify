#if defined(AMPIFY_WITH_XAML)

#include "sidebar_selection.hpp"

#include <cstddef>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Navigation.h>

namespace ampify::win {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

constexpr std::size_t kWalkLimit = 2000;  // the frame is among the first elements beside the pane

// The frame of Apple Music's pages, null before its layout.
controls::Frame PagesFrame(const controls::NavigationView& sidebar) {
    std::vector<xaml::DependencyObject> queue;
    if (auto content = sidebar.Content().try_as<xaml::DependencyObject>()) queue.push_back(content);
    for (std::size_t i = 0; i < queue.size() && queue.size() < kWalkLimit; i++) {
        const auto element = queue[i];  // not a reference: the queue grows below
        if (auto frame = element.try_as<controls::Frame>(); frame && frame.Name() == L"ContentFrame") return frame;
        const int count = xaml::Media::VisualTreeHelper::GetChildrenCount(element);
        for (int child = 0; child < count; child++) {
            queue.push_back(xaml::Media::VisualTreeHelper::GetChild(element, child));
        }
    }
    return nullptr;
}

}  // namespace

controls::NavigationViewItemBase ShownEntry(const controls::NavigationView& sidebar,
                                            const winrt::Windows::Foundation::IInspectable& entry) {
    auto shown = entry.try_as<controls::NavigationViewItemBase>();
    return shown ? shown : sidebar.ContainerFromMenuItem(entry).try_as<controls::NavigationViewItemBase>();
}

std::string EntryKey(const controls::NavigationViewItemBase& shown) {
    if (!shown) return {};
    std::string key = winrt::to_string(shown.Name());
    return key.empty() ? winrt::to_string(xaml::Automation::AutomationProperties::GetAutomationId(shown)) : key;
}

void SelectWithoutNavigating(const controls::NavigationView& sidebar,
                             const winrt::Windows::Foundation::IInspectable& item) {
    using NavigatingArgs = xaml::Navigation::NavigatingCancelEventArgs;
    controls::Frame::Navigating_revoker stay;  // Apple Music navigates before the setter returns
    if (auto frame = PagesFrame(sidebar)) {
        stay = frame.Navigating(winrt::auto_revoke, [](auto&&, NavigatingArgs const& args) noexcept {
            try {
                args.Cancel(true);
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    }
    sidebar.SelectedItem(item);
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
