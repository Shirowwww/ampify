// Apple Music's Settings page around and under Ampify's: its list, and the clip that keeps the pages Apple slides there
// off the sidebar.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

namespace ampify::win::ui_service_detail {

// The list of Apple's Settings while it is the page Apple Music shows, else null. It is found at each walk of the window
// (Discover).
xaml::FrameworkElement ShownSettingsList(const WindowContext& context) {
    xaml::FrameworkElement list = context.foundMainSettings.get();
    return list && list.IsLoaded() ? list : nullptr;
}

// Cuts what `element` draws past its left and right edges, at its size from now on. Up and down stay open: a page runs
// under the see-through play bar and comes in from below.
SideClip ClipSides(const xaml::FrameworkElement& element) {
    constexpr float kOpen = 4096;
    SideClip held;
    held.element = winrt::make_weak(element);
    held.clip = media::RectangleGeometry();
    auto fit = [clip = held.clip](double width, double height) {
        clip.Rect({0, -kOpen, static_cast<float>(width), static_cast<float>(height) + 2 * kOpen});
    };
    fit(element.ActualWidth(), element.ActualHeight());
    held.size = element.SizeChanged([fit](IInspectable const&, xaml::SizeChangedEventArgs const& args) noexcept {
        try {
            fit(args.NewSize().Width, args.NewSize().Height);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    element.Clip(held.clip);
    return held;
}

// Settings' subpages slide inside Settings, whose pages are opaque, and nothing cuts them at its edge: the list that
// leaves was drawn over the sidebar for 150 ms, with Apple's own subpages as with Ampify's. Each visit makes a new page.
// A clip a theme gave the page stays.
void KeepSettingsOffSidebar(WindowContext& context) {
    xaml::FrameworkElement page = context.foundSettingsRoot.get();
    if (!page || page.Clip()) return;  // cut already, by Ampify or by a theme
    if (context.settingsClip.element.get() == page) {
        page.Clip(context.settingsClip.clip);  // a theme took its own off
        return;
    }
    ReleaseSettingsClip(context);
    context.settingsClip = ClipSides(page);
}

void ReleaseSettingsClip(WindowContext& context) noexcept {
    try {
        if (xaml::FrameworkElement page = context.settingsClip.element.get()) {
            page.SizeChanged(context.settingsClip.size);
            if (page.Clip() == context.settingsClip.clip) page.Clip(nullptr);
        }
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    context.settingsClip = {};
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
