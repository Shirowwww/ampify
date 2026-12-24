#if defined(AMPIFY_WITH_XAML)

#include "blended_video.hpp"

#include <chrono>
#include <cstddef>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../xaml/xaml_chrome.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace media = xaml::Media;

constexpr double kBlended = 0.99;
constexpr auto kOldWalk = std::chrono::seconds(15);  // a theme walks the tree more often
constexpr auto kNextWalk = std::chrono::seconds(5);
constexpr std::size_t kSearchLimit = 12000;

// Interface thread only.
std::chrono::steady_clock::time_point& LastWalk() {
    static std::chrono::steady_clock::time_point last;
    return last;
}

std::vector<xaml::FrameworkElement> FindPresenters() {
    std::vector<xaml::FrameworkElement> found;
    xaml::Window window = AppWindowOf(WindowRole::Main);
    if (!window || !window.Content()) return found;
    std::vector<xaml::DependencyObject> queue{window.Content()};
    for (std::size_t i = 0; i < queue.size() && queue.size() < kSearchLimit; i++) {
        if (auto presenter = queue[i].try_as<xaml::Controls::MediaPlayerPresenter>()) {
            found.push_back(presenter);
            continue;
        }
        const int count = media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(media::VisualTreeHelper::GetChild(queue[i], child));
    }
    return found;
}

// The presenter, inside the player's template: a theme and Apple set the opacity of the player around it.
void Blend(const std::vector<xaml::FrameworkElement>& presenters) {
    for (const xaml::FrameworkElement& presenter : presenters) {
        if (presenter.Opacity() > kBlended) presenter.Opacity(kBlended);
    }
}

}  // namespace

void BlendVideos(const std::vector<xaml::FrameworkElement>& presenters) noexcept {
    try {
        LastWalk() = std::chrono::steady_clock::now();
        Blend(presenters);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

void KeepVideosBlended(Journal&) noexcept {
    try {
        static std::chrono::steady_clock::time_point ownWalk;
        const auto now = std::chrono::steady_clock::now();
        if (now - LastWalk() <= kOldWalk || now - ownWalk <= kNextWalk) return;
        ownWalk = now;
        Blend(FindPresenters());
    } catch (...) {
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
