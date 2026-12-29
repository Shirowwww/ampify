#pragma once

// The pictures of the panel shown after an update (ui_service_whats_new.cpp): one for each highlight, drawn from a few
// values over the moving cover (ReleaseScene).

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include <string>

#include "../../core/kit/release_screen.hpp"

namespace ampify::win::ui_service_detail {

template <typename Work>
void Guarded(Work&& work) noexcept {
    try {
        work();
    } catch (...) {
        // A handler runs inside Apple Music's XAML frame: nothing may escape it.
    }
}

media::SolidColorBrush Solid(std::uint32_t rgb, std::uint8_t alpha = 255);

// Text over the cover, white whatever the theme.
controls::TextBlock CoverText(const std::string& text, double size, std::uint16_t weight);

// Nothing for a highlight that shows the cover alone. `moving` receives the timer of a picture that goes on moving: the
// caller stops it before the picture goes.
xaml::FrameworkElement HighlightPicture(const ReleaseScene& scene, dispatching::DispatcherQueueTimer& moving);

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
