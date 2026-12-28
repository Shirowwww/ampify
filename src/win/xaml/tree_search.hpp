#pragma once
// The walks of Apple Music's live tree, and the search for the first element that fits. Interface thread only.

#if defined(AMPIFY_WITH_XAML)

#include <cstddef>
#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace ampify::win {

// What a walk does after an element it was given: goes into its children, passes over them, or ends.
enum class TreeStep { Into, Past, Stop };

// Nearest level first, `root` first; `more(looked, queued)` is asked before each element. Gives the elements queued.
template <typename More, typename Visit>
std::vector<winrt::Microsoft::UI::Xaml::DependencyObject> VisitByLevels(
    const winrt::Microsoft::UI::Xaml::DependencyObject& root, More&& more, Visit&& visit) {
    using winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper;
    std::vector<winrt::Microsoft::UI::Xaml::DependencyObject> queue{root};
    for (std::size_t i = 0; i < queue.size() && more(i, queue.size()); i++) {
        const TreeStep step = visit(queue[i]);
        if (step == TreeStep::Stop) break;
        if (step == TreeStep::Past) continue;
        const int count = VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(VisualTreeHelper::GetChild(queue[i], child));
    }
    return queue;
}

// At most `limit` elements are looked at.
template <typename Visit>
std::vector<winrt::Microsoft::UI::Xaml::DependencyObject> VisitBreadthFirst(
    const winrt::Microsoft::UI::Xaml::DependencyObject& root, std::size_t limit, Visit&& visit) {
    return VisitByLevels(root, [limit](std::size_t looked, std::size_t) { return looked < limit; }, visit);
}

// Ends once `limit` elements are queued, with some of them not yet looked at.
template <typename Visit>
std::vector<winrt::Microsoft::UI::Xaml::DependencyObject> VisitWhileQueueUnder(
    const winrt::Microsoft::UI::Xaml::DependencyObject& root, std::size_t limit, Visit&& visit) {
    return VisitByLevels(root, [limit](std::size_t, std::size_t queued) { return queued < limit; }, visit);
}

// The `levels` levels under `root`, `root` excluded, each branch to its end first. True when `visit` ended the walk.
template <typename Visit>
bool VisitDepthFirst(const winrt::Microsoft::UI::Xaml::DependencyObject& root, int levels, Visit&& visit) {
    using winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper;
    if (!root || levels <= 0) return false;
    const int count = VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        const auto child = VisualTreeHelper::GetChild(root, i);
        const TreeStep step = visit(child);
        if (step == TreeStep::Stop) return true;
        if (step == TreeStep::Into && VisitDepthFirst(child, levels - 1, visit)) return true;
    }
    return false;
}

// The first T that `accept` takes, `root` included, nearest level first; at most `limit` elements are looked at.
template <typename T = winrt::Microsoft::UI::Xaml::FrameworkElement, typename Accept>
T FindBreadthFirst(const winrt::Microsoft::UI::Xaml::DependencyObject& root, std::size_t limit, Accept&& accept) {
    T result{nullptr};
    if (!root) return result;
    VisitBreadthFirst(root, limit, [&](const winrt::Microsoft::UI::Xaml::DependencyObject& element) {
        auto found = element.try_as<T>();
        if (!found || !accept(found)) return TreeStep::Into;
        result = found;
        return TreeStep::Stop;
    });
    return result;
}

// The first T that `accept` takes in the `levels` levels under `root`, `root` excluded, each branch to its end first.
template <typename T = winrt::Microsoft::UI::Xaml::FrameworkElement, typename Accept>
T FindDepthFirst(const winrt::Microsoft::UI::Xaml::DependencyObject& root, int levels, Accept&& accept) {
    T result{nullptr};
    VisitDepthFirst(root, levels, [&](const winrt::Microsoft::UI::Xaml::DependencyObject& element) {
        auto found = element.try_as<T>();
        if (!found || !accept(found)) return TreeStep::Into;
        result = found;
        return TreeStep::Stop;
    });
    return result;
}

// An empty `name` takes any element.
template <typename T>
bool HasName(const T& element, std::wstring_view name) {
    if (name.empty()) return true;
    const auto named = element.template try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>();
    return named && named.Name() == name;
}

template <typename T = winrt::Microsoft::UI::Xaml::FrameworkElement>
T FindBreadthFirstNamed(const winrt::Microsoft::UI::Xaml::DependencyObject& root, std::wstring_view name,
                        std::size_t limit) {
    return FindBreadthFirst<T>(root, limit, [name](const T& found) { return HasName(found, name); });
}

template <typename T = winrt::Microsoft::UI::Xaml::FrameworkElement>
T FindDepthFirstNamed(const winrt::Microsoft::UI::Xaml::DependencyObject& root, std::wstring_view name, int levels) {
    return FindDepthFirst<T>(root, levels, [name](const T& found) { return HasName(found, name); });
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
