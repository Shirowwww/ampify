#include "lyrics_overlay.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <vector>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace media = xaml::Media;

constexpr wchar_t kHostName[] = L"TimeBasedLyricsHost";
constexpr wchar_t kOverlayName[] = L"FadeOverlay";

struct Shown {
    winrt::weak_ref<xaml::UIElement> host;
    winrt::weak_ref<xaml::UIElement> overlay;
    double hostOpacity = 1;  // Apple's own, put back when nobody needs the lines
    unsigned who = 0;
};

// Never destroyed: it holds XAML references, released with the process.
std::vector<Shown>& All() {
    static auto* all = new std::vector<Shown>();
    return *all;
}

xaml::UIElement OverlayBeside(const xaml::UIElement& host) {
    xaml::DependencyObject around = media::VisualTreeHelper::GetParent(host);
    const int count = around ? media::VisualTreeHelper::GetChildrenCount(around) : 0;
    for (int child = 0; child < count; child++) {
        auto element = media::VisualTreeHelper::GetChild(around, child).try_as<xaml::FrameworkElement>();
        if (element && element.Name() == kOverlayName) return element;
    }
    return nullptr;
}

}  // namespace

bool HoldsLyricsLines(const xaml::UIElement& element) {
    auto host = element.try_as<xaml::FrameworkElement>();
    return host && host.Name() == kHostName;
}

void ShowOwnLines(const xaml::UIElement& host, OwnLines who, bool show) {
    if (!host) return;
    std::vector<Shown>& all = All();
    std::erase_if(all, [](const Shown& item) { return !item.host.get() || !item.overlay.get(); });
    auto found = std::find_if(all.begin(), all.end(), [&](const Shown& item) { return item.host.get() == host; });
    if (found == all.end()) {
        xaml::UIElement overlay = show ? OverlayBeside(host) : nullptr;
        if (!overlay) return;  // nothing shown yet, or an Apple Music without the copy
        all.push_back({winrt::make_weak(host), winrt::make_weak(overlay), host.Opacity(), 0});
        found = all.end() - 1;
    }
    const auto bit = static_cast<unsigned>(who);
    found->who = show ? found->who | bit : found->who & ~bit;
    xaml::UIElement overlay = found->overlay.get();
    if (found->who == 0) {
        host.Opacity(found->hostOpacity);
        overlay.Opacity(1);
        all.erase(found);
        return;
    }
    if (host.Opacity() != 1) host.Opacity(1);
    if (overlay.Opacity() != 0) overlay.Opacity(0);
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
