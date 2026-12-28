#pragma once
// `background: own(0.4)`: an element in the colour Apple Music gives it, at an opacity of the theme's. Apple sets that
// colour again at each page (the window's tint panel); the theme's takes its place in the same frame.

#if defined(AMPIFY_WITH_XAML)

#include <cstdint>
#include <functional>
#include <memory>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/theme/element_table.hpp"
#include "../../core/theme/properties.hpp"
#include "../../core/theme/tree.hpp"

namespace ampify::win {

class OwnColours {
public:
    using Brush = winrt::Microsoft::UI::Xaml::Media::Brush;

    explicit OwnColours(theme::ElementTables& tables)
        : m_entries(tables, theme::WhenDead(&Entry::element),
                    {.release = [](theme::NodeId, Entry& entry) { Stop(entry); },
                     .whenTaken = theme::WhenTaken::Sweep}) {}
    OwnColours(const OwnColours&) = delete;
    OwnColours& operator=(const OwnColours&) = delete;
    ~OwnColours() { m_entries.DropAll(); }

    // Paints the background of `object` (a Panel or a Border, else false) with `value` (theme::FollowsOwnColour) and
    // follows it. `painted` gets each brush put there, this first one too. Interface thread, as everything here.
    bool Follow(theme::NodeId id, const winrt::Microsoft::UI::Xaml::DependencyObject& object, const theme::Value& value,
                std::function<void(const Brush&)> painted);

    // Another value of the theme takes the background: Apple's colour is kept for the next Follow.
    void Pause(theme::NodeId id) noexcept;

    // Stops following. True when it did follow: `apple` is then the last brush Apple Music gave the element.
    bool Drop(theme::NodeId id, Brush& apple);

private:
    struct Entry {
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::FrameworkElement> element;  // Apple's: a weak reference resolves
        theme::Value value;
        theme::Argb shown;    // the element's colour as the theme shows it
        bool clear = false;  // Apple Music gave none
        Brush apple{nullptr};
        Brush ours{nullptr};
        std::int64_t token = 0;
        bool paused = false;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer cleared{nullptr};
        std::function<void(const Brush&)> painted;
    };

    void OnChanged(theme::NodeId id);
    static void Paint(Entry& entry, const winrt::Microsoft::UI::Xaml::FrameworkElement& element);
    static void Stop(Entry& entry) noexcept;

    theme::ElementTable<Entry> m_entries;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);  // the handlers do nothing once this is gone
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
