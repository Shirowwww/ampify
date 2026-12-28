#pragma once
// An entry of Apple Music's sidebar: what names it, and lighting it for the page already shown. Compiled only with
// AMPIFY_WITH_XAML.

#if defined(AMPIFY_WITH_XAML)

#include <string>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace ampify::win {

// The entry as the sidebar shows it: itself, or what the sidebar made from it. Null while it shows nothing for it.
winrt::Microsoft::UI::Xaml::Controls::NavigationViewItemBase ShownEntry(
    const winrt::Microsoft::UI::Xaml::Controls::NavigationView& sidebar,
    const winrt::Windows::Foundation::IInspectable& entry);

// The entry's name, which outlives Apple Music building its sidebar again. Empty when it has none, or for null.
std::string EntryKey(const winrt::Microsoft::UI::Xaml::Controls::NavigationViewItemBase& shown);

// Gives the sidebar's selection back to `item`, the entry of the page that shows. Apple Music goes to the page of an
// entry selected in code as after a click, unless it is the very object of its page: once the sidebar was built again,
// the page was read a second time and lost its place. Interface thread. Throws when the sidebar left the window.
void SelectWithoutNavigating(const winrt::Microsoft::UI::Xaml::Controls::NavigationView& sidebar,
                             const winrt::Windows::Foundation::IInspectable& item);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
