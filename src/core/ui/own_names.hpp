#pragma once

// The names Ampify gives the elements it adds to Apple Music's window, for the files that look for them again.

namespace ampify::own_ui {

// Before every one of them, and before those uirender::ElementName makes.
inline constexpr char kPrefix[] = "AMPIFY_";

inline constexpr wchar_t kSidebarEntries[] = L"AMPIFY_SidebarHost";  // the panel of the elements' entries
inline constexpr wchar_t kSidebarPin[] = L"AMPIFY_SidebarPin";       // the hover sidebar's pin, in the header
inline constexpr char kPageHost[] = "AMPIFY_PageHost";               // the app pages, beside Apple's frame

}  // namespace ampify::own_ui
