#pragma once

// apple.close = tray (the Ampify page, "Closing the window"): closing Apple Music's main window hides it behind an
// icon of the notification area instead of quitting, and the music goes on. A click on the icon brings the window back;
// its menu shows it or quits. This icon is Apple Music's, shown only while the window hides, apart from Ampify's own
// (tray.hpp). The main window's WM_CLOSE is caught by a subclass, before WinUI turns it into AppWindow.Closing, so
// Apple Music never starts to shut down. Compiled only with AMPIFY_WITH_XAML.

#include <windows.h>

namespace ampify::win {

// The icon's hidden window, and the message that makes Apple Music quit for real (the menu's Quit). The installer posts
// it, since closing the main window would only hide it again.
inline constexpr wchar_t kCloseToTrayWindowClass[] = L"AmpifyCloseToTrayWindow";
inline constexpr UINT kCloseToTrayQuitMessage = WM_APP + 0x43;

}  // namespace ampify::win

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

#include "../../core/base/journal.hpp"

namespace ampify::win {

// Call on the main window's interface thread, at each refresh of that window. Nothing is touched until the rule is
// first on; turning it off while the window is hidden shows the window again.
void FollowCloseRule(const winrt::Microsoft::UI::Xaml::Window& mainWindow, bool toTray, Journal& journal) noexcept;

// Any thread, for when Ampify stops: removes the icon and shows the window if it is hidden.
void ReleaseCloseToTray() noexcept;

// From a later AppleMusic.exe (started again from the Start menu, or for a music:// link): asks the first one to show
// its window when it hides in the notification area. True when such a window was found.
bool WakeHiddenWindow() noexcept;

}  // namespace ampify::win

#endif
