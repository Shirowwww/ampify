#if defined(AMPIFY_WITH_XAML)

#include "blended_video.hpp"

#include <chrono>
#include <cstddef>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../artwork/video_rewind.hpp"
#include "../xaml/tree_search.hpp"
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
    VisitWhileQueueUnder(window.Content(), kSearchLimit, [&](const xaml::DependencyObject& node) {
        auto presenter = node.try_as<xaml::Controls::MediaPlayerPresenter>();
        if (!presenter) return TreeStep::Into;
        found.push_back(presenter);
        return TreeStep::Past;
    });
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

void RewindVideos(const std::vector<xaml::FrameworkElement>& presenters) noexcept {
    try {
        for (const xaml::FrameworkElement& presenter : presenters) {
            RewindBeforeEnd(presenter.as<xaml::Controls::MediaPlayerPresenter>().MediaPlayer());
        }
    } catch (...) {
    }
}

void KeepVideos(Journal&) noexcept {
    try {
        static std::chrono::steady_clock::time_point ownWalk;
        const auto now = std::chrono::steady_clock::now();
        if (now - LastWalk() <= kOldWalk || now - ownWalk <= kNextWalk) return;
        ownWalk = now;
        const std::vector<xaml::FrameworkElement> presenters = FindPresenters();
        RewindVideos(presenters);
        Blend(presenters);
    } catch (...) {
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
