#pragma once

// What the large panels Ampify opens by itself are made of: the changes after an update (ui_service_whats_new.cpp) and
// the choice of a look at the first start (ui_service_welcome.cpp).

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

namespace ampify::win::ui_service_detail {

inline constexpr double kPanelWidth = 900;
inline constexpr double kPanelWindowMargin = 24;

// Text of a panel, larger than a settings row's; `dim` for what explains.
controls::TextBlock PanelText(const std::string& text, double size, std::uint16_t weight, bool dim);
// Apple Music's text font, which its text styles carry and its button styles do not.
media::FontFamily TextFont();
// A button that shows under the pointer only.
controls::Button QuietButton(const std::string& text);
// A column `first` wide, then the rest.
controls::Grid TwoColumns(double first);
// WinUI's dialog is 548 wide with a margin inside: a panel is kPanelWidth wide and drawn up to its edges.
void WidenDialog(const controls::ContentDialog& dialog);

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
