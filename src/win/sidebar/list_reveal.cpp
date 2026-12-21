#include "list_reveal.hpp"

#if defined(AMPIFY_WITH_XAML)

#include "../system/win_common.hpp"
#include "../xaml/winrt_abi.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "../xaml/xaml_chrome.hpp"

#include "../../core/player/amp_abi.hpp"
#include "../../core/base/journal.hpp"
#include "../../core/ui/ui_watchdog.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

constexpr wchar_t kContentFrame[] = L"ContentFrame";
constexpr int kWalkLimit = 8000;       // elements walked under the page to find its lists
constexpr std::uint32_t kRowLimit = 20000;  // items read in one list: a library of that size is rare
constexpr double kMiddle = 0.5;        // the row is brought to the middle of the page, clear of the playback bar

// A card (an album, a playlist: SquareLockup, posters) is "now playing" too when the song plays from it: Home showed
// the card of the playlist playing, and goTo("song") scrolled to it. Only a song's row counts (TrackLockup).
bool IsCard(const IInspectable& item) {
    const winrt::hstring name = winrt::get_class_name(item);  // kept: a view of the temporary would outlive it
    const std::wstring_view kind = name;
    return kind.find(L"Lockup") != std::wstring_view::npos && kind.find(L"Track") == std::wstring_view::npos;
}

// True when Apple's model of the row says it stands for the song playing.
bool IsNowPlaying(const IInspectable& item) {
    if (!item || IsCard(item)) return false;
    rt::Ref unknown(winrt::detach_abi(item.as<winrt::Windows::Foundation::IUnknown>()));
    rt::Ref status;
    if (!rt::Query(unknown, rt::GuidOf(amp::kIidItemStatusProvider), status)) return false;
    std::uint8_t playing = 0;
    return SUCCEEDED(rt::CallSlot(status, amp::slot::kStatusIsNowPlayingItem, &playing)) && playing != 0;
}

// The page's own lists, outer first: Apple's pages are lists of sections, a track list among them.
void FindLists(const xaml::DependencyObject& root, std::vector<controls::ListViewBase>& lists,
               std::vector<controls::ItemsRepeater>& repeaters) {
    ampify::ActivityScope activity("track list search");
    std::vector<xaml::DependencyObject> queue{root};
    for (std::size_t i = 0; i < queue.size() && queue.size() < static_cast<std::size_t>(kWalkLimit); i++) {
        if (auto list = queue[i].try_as<controls::ListViewBase>()) lists.push_back(list);
        if (auto repeater = queue[i].try_as<controls::ItemsRepeater>()) repeaters.push_back(repeater);
        int count = xaml::Media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(xaml::Media::VisualTreeHelper::GetChild(queue[i], child));
    }
}

xaml::BringIntoViewOptions Centred() {
    xaml::BringIntoViewOptions options;
    options.VerticalAlignmentRatio(kMiddle);
    options.AnimationDesired(true);
    return options;
}

bool RevealIn(const controls::ListViewBase& list) {
    auto items = list.Items();
    const std::uint32_t count = std::min(items.Size(), kRowLimit);
    for (std::uint32_t i = 0; i < count; i++) {
        IInspectable item = items.GetAt(i);
        if (!IsNowPlaying(item)) continue;
        list.ScrollIntoView(item);
        list.UpdateLayout();
        if (auto row = list.ContainerFromItem(item).try_as<xaml::UIElement>()) row.StartBringIntoView(Centred());
        // As a click selects a row: Apple plays on a double click or Enter only.
        if (list.SelectionMode() != controls::ListViewSelectionMode::None) list.SelectedItem(item);
        return true;
    }
    return false;
}

bool RevealIn(const controls::ItemsRepeater& repeater) {
    auto source = repeater.ItemsSourceView();
    if (!source) return false;
    const auto count = static_cast<std::uint32_t>(std::min<std::int32_t>(source.Count(), kRowLimit));
    for (std::uint32_t i = 0; i < count; i++) {
        if (!IsNowPlaying(source.GetAt(static_cast<std::int32_t>(i)))) continue;
        if (auto row = repeater.GetOrCreateElement(static_cast<std::int32_t>(i))) {
            repeater.UpdateLayout();
            row.StartBringIntoView(Centred());
        }
        return true;
    }
    return false;
}

xaml::DependencyObject PageRoot(const xaml::DependencyObject& content) {
    std::vector<xaml::DependencyObject> queue{content};
    for (std::size_t i = 0; i < queue.size() && queue.size() < static_cast<std::size_t>(kWalkLimit); i++) {
        if (auto frame = queue[i].try_as<controls::Frame>(); frame && frame.Name() == kContentFrame) return frame;
        int count = xaml::Media::VisualTreeHelper::GetChildrenCount(queue[i]);
        for (int child = 0; child < count; child++) queue.push_back(xaml::Media::VisualTreeHelper::GetChild(queue[i], child));
    }
    return nullptr;
}

}  // namespace

bool RevealPlayingRow(Journal& journal) noexcept {
    try {
        xaml::Window window = AppWindowOf(WindowRole::Main);
        auto content = window ? window.Content() : nullptr;
        xaml::DependencyObject page = content ? PageRoot(content) : nullptr;
        if (!page) {
            journal.Write("Go to: no page on screen");
            return false;
        }
        std::vector<controls::ListViewBase> lists;
        std::vector<controls::ItemsRepeater> repeaters;
        FindLists(page, lists, repeaters);
        for (const auto& list : lists) {
            if (RevealIn(list)) return true;
        }
        for (const auto& repeater : repeaters) {
            if (RevealIn(repeater)) return true;
        }
        journal.Write("Go to: the song playing is in no list of this page (" + std::to_string(lists.size()) +
                      " list(s), " + std::to_string(repeaters.size()) + " repeater(s))");
        return false;
    } catch (const winrt::hresult_error& error) {
        journal.Write("Go to: the list could not be scrolled (" + winrt::to_string(error.message()) + ")");
    } catch (...) {
        // Runs inside Apple Music's XAML frame: nothing may escape it.
    }
    return false;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
