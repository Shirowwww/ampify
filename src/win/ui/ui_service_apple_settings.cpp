// Apple Music's Settings page around and under the Ampify page: its list and its trail, the same trail for the Ampify
// page, and the clip that keeps the pages Apple slides there off the sidebar.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include <charconv>
#include <system_error>

namespace ampify::win::ui_service_detail {

namespace {

constexpr int kTrailAbove = 3;  // DetailFrame, its presenter, then the grid that holds the trail's header too
constexpr int kTrailDepth = 4;  // the trail sits 3 levels under that grid
constexpr int kItemDepth = 5;   // an item's parts, 1 to 4 levels under the trail
constexpr int kPartDepth = 3;

// The trail's last item, the page that shows: its presenter is visible in that item only.
xaml::DependencyObject LastItemOf(const xaml::DependencyObject& parent, int depth) {
    if (depth <= 0) return nullptr;
    for (int i = 0, count = media::VisualTreeHelper::GetChildrenCount(parent); i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(parent, i);
        if (child.try_as<controls::BreadcrumbBarItem>()) {
            auto shown = FindNamedBelow(child, L"PART_LastItemContentPresenter", kPartDepth).try_as<xaml::UIElement>();
            if (shown && shown.Visibility() == xaml::Visibility::Visible) return child;
            continue;
        }
        if (auto found = LastItemOf(child, depth - 1)) return found;
    }
    return nullptr;
}

controls::TextBlock FirstText(const xaml::DependencyObject& parent, int depth) {
    if (!parent || depth <= 0) return nullptr;
    for (int i = 0, count = media::VisualTreeHelper::GetChildrenCount(parent); i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(parent, i);
        if (auto text = child.try_as<controls::TextBlock>()) return text;
        if (auto found = FirstText(child, depth - 1)) return found;
    }
    return nullptr;
}

std::wstring XmlValue(std::wstring_view text) {
    std::wstring safe;
    for (wchar_t c : text) {
        switch (c) {
            case L'&': safe += L"&amp;"; break;
            case L'<': safe += L"&lt;"; break;
            case L'\'': safe += L"&apos;"; break;
            default: safe += c;
        }
    }
    return safe;
}

// XAML text names its weights.
const wchar_t* WeightName(int weight) {
    constexpr const wchar_t* kNames[] = {L"Thin", L"ExtraLight", L"Light", L"Normal", L"Medium",
                                         L"SemiBold", L"Bold", L"ExtraBold", L"Black"};
    return kNames[std::clamp((weight + 50) / 100, 1, 9) - 1];
}

// The text of an item, in Apple's font: the trail's buttons draw theirs in WebDings inside Apple Music, where the
// style of Button asks for it. Its colour is the item's, which follows the pointer.
xaml::DataTemplate ItemTemplate(const controls::TextBlock& model) {
    // to_chars, not to_wstring: XAML wants a dot, whatever the C locale of the process says.
    char size[32] = {};
    const auto written = std::to_chars(size, size + sizeof(size) - 1, model.FontSize());
    if (written.ec != std::errc{}) return nullptr;
    return LoadKitXaml(L"<DataTemplate " + std::wstring(KitXmlns()) + L"><TextBlock Text='{Binding}' TextWrapping='NoWrap'" +
                       L" FontFamily='" + XmlValue(model.FontFamily().Source()) + L"' FontSize='" +
                       std::wstring(size, written.ptr) + L"' FontWeight='" + WeightName(model.FontWeight().Weight) +
                       L"'/></DataTemplate>")
        .try_as<xaml::DataTemplate>();
}

// Apple's trail when Settings is not there to read it from: the style of its text, and the sizes of its chevron, which
// Apple's page sets over WinUI's (1.1792).
constexpr const wchar_t* kTrailTextStyle = L"ExtraLargeTitleEmphTextBlockStyle";
constexpr double kChevronSize = 16;
constexpr xaml::Thickness kChevronPadding{11, 4, 12, 0};

}  // namespace

// Apple's Settings while its list is the page Apple Music shows, or nothing. The list is found at each walk of the
// window (Discover).
std::optional<AppleSettings> ShownAppleSettings(const WindowContext& context) {
    AppleSettings found;
    found.list = context.foundMainSettings.get();
    controls::Frame frame = ContentFrame(context);
    if (!frame || !found.list || !found.list.IsLoaded()) return std::nullopt;
    int above = 0;
    xaml::DependencyObject node = media::VisualTreeHelper::GetParent(found.list);
    for (; node && node != frame; node = media::VisualTreeHelper::GetParent(node)) {
        auto element = node.try_as<xaml::FrameworkElement>();
        if (!found.detail && element && element.Name() == L"DetailFrame") found.detail = element;
        if (!found.detail || found.trail || above++ >= kTrailAbove) continue;
        found.trail = FindNamedBelow(node, L"NavigationBreadcrumbBar", kTrailDepth).try_as<controls::BreadcrumbBar>();
    }
    if (!node || !found.trail) return std::nullopt;
    return found;
}

// The word of Apple's trail, in the app's language; empty when it cannot be read.
winrt::hstring SettingsName(const AppleSettings& settings) {
    controls::TextBlock text = FirstText(LastItemOf(settings.trail, kItemDepth), kItemDepth);
    return text ? text.Text() : winrt::hstring();
}

// WinUI's trail of this path that looks like Apple's in Settings, read from Apple's own while `settings` shows, so one
// takes the other's place without a move. Null when its template cannot be made.
controls::BreadcrumbBar MakeTrail(const std::optional<AppleSettings>& settings, const std::vector<PathStep>& path) {
    xaml::DependencyObject item = settings ? LastItemOf(settings->trail, kItemDepth) : nullptr;
    controls::TextBlock model = FirstText(item, kItemDepth);
    if (!model) {
        model = controls::TextBlock();
        if (auto style = ThemeResource(kTrailTextStyle).try_as<xaml::Style>()) model.Style(style);
    }
    xaml::DataTemplate text = ItemTemplate(model);
    if (!text) return nullptr;
    double chevronSize = kChevronSize;
    xaml::Thickness chevronPadding = kChevronPadding;
    auto chevron = item ? FindNamedBelow(item, L"PART_ChevronTextBlock", kPartDepth).try_as<controls::TextBlock>() : nullptr;
    if (chevron) {
        chevronSize = chevron.FontSize();
        chevronPadding = chevron.Padding();
    }
    controls::BreadcrumbBar bar;
    Name(bar, "AMPIFY_PageTrail");
    // WinUI's template looks its sizes up from the bar.
    bar.Resources().Insert(winrt::box_value(L"BreadcrumbBarChevronFontSize"), winrt::box_value(chevronSize));
    bar.Resources().Insert(winrt::box_value(L"BreadcrumbBarChevronPadding"), winrt::box_value(chevronPadding));
    bar.ItemTemplate(text);
    auto names = winrt::single_threaded_observable_vector<IInspectable>();
    for (const PathStep& step : path) names.Append(winrt::box_value(step.name));
    bar.ItemsSource(names);
    return bar;
}

// Where Apple's trail and list stand in Apple's frame: a theme may have moved them.
std::optional<SettingsPlace> PlaceOfSettings(const WindowContext& context) {
    std::optional<AppleSettings> settings = ShownAppleSettings(context);
    if (!settings || !settings->trail.IsLoaded() || !settings->detail.IsLoaded()) return std::nullopt;
    controls::Frame frame = ContentFrame(context);
    if (!frame || !frame.IsLoaded()) return std::nullopt;
    winrt::Windows::Foundation::Point trail{};
    winrt::Windows::Foundation::Point list{};
    try {
        trail = settings->trail.TransformToVisual(frame).TransformPoint({0, 0});
        list = settings->detail.TransformToVisual(frame).TransformPoint({0, 0});
    } catch (const winrt::hresult_error&) {
        return std::nullopt;  // Apple rebuilt its Settings in between: the next refresh reads the new ones
    }
    SettingsPlace place;
    place.trailX = trail.X;
    place.trailY = trail.Y;
    place.trailHeight = settings->trail.ActualHeight();
    place.listX = list.X;
    place.listY = list.Y;
    place.listRight = frame.ActualWidth() - list.X - settings->detail.ActualWidth();
    if (place.trailHeight <= 0 || place.listY < place.trailY) return std::nullopt;  // not laid out yet
    return place;
}

// How far in Apple's list starts its rows, from Ampify's own row among them (WatchSettingsEntry).
double SettingsInset(const WindowContext& context, const AppleSettings& settings) {
    controls::Button row = context.settingsEntry;
    if (!row || !row.IsLoaded() || context.entryPage.get() != settings.list) return 0;
    try {
        return std::max(0.0f, row.TransformToVisual(settings.list).TransformPoint({0, 0}).X);
    } catch (const winrt::hresult_error&) {
        return 0;  // the row left Apple's list in between
    }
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
