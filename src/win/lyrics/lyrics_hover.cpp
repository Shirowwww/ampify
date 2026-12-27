#include "lyrics_hover.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>

#include <vector>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;

constexpr std::size_t kSearchLimit = 4000;  // elements walked in a lyrics view to find its lines
constexpr wchar_t kLineClass[] = L"AMP.UI.Views.KaraokeLyricsLine";
constexpr wchar_t kContentName[] = L"ContentGrid";  // the root of a line, which holds its words and translation

// Without a brush, a panel is seen by the pointer only where its children are. A theme's own brush does as well.
void FillWithNothing(const xaml::DependencyObject& line) {
    if (media::VisualTreeHelper::GetChildrenCount(line) == 0) return;  // its template is not there yet
    auto content = media::VisualTreeHelper::GetChild(line, 0).try_as<controls::Grid>();
    if (!content || content.Name() != kContentName || content.Background()) return;
    content.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0, 255, 255, 255}));
}

}  // namespace

std::size_t LetLinesFeelPointer(const xaml::FrameworkElement& view) {
    std::size_t lines = 0;
    std::vector<xaml::DependencyObject> queue{view};
    for (std::size_t i = 0; i < queue.size() && queue.size() < kSearchLimit; i++) {
        if (queue[i].try_as<controls::Control>() && winrt::get_class_name(queue[i]) == kLineClass) {
            FillWithNothing(queue[i]);
            lines++;
            continue;
        }
        const int count = media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(media::VisualTreeHelper::GetChild(queue[i], child));
    }
    return lines;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
