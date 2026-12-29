#include "wide_dialog.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <cmath>

#include "ui_renderer_detail.hpp"

namespace ampify::win::ui_service_detail {

controls::TextBlock PanelText(const std::string& text, double size, std::uint16_t weight, bool dim) {
    controls::TextBlock block = MakeText(std::wstring(Wide(text)), "body", dim);
    block.Opacity(1);  // the secondary brush is dim enough
    block.FontSize(size);
    block.LineHeight(std::round(size * 1.42));
    block.FontWeight(winrt::Windows::UI::Text::FontWeight{weight});
    return block;
}

media::FontFamily TextFont() { return PanelText("", 14, 400, false).FontFamily(); }

controls::Button QuietButton(const std::string& text) {
    auto button = LoadXaml<controls::Button>(L"<Button " + std::wstring(kXmlns) +
                                             L" Background='Transparent' BorderThickness='0' Padding='10,8,10,8' CornerRadius='6'/>");
    if (!button) button = controls::Button();
    button.FontFamily(TextFont());
    if (!text.empty()) button.Content(winrt::box_value(Wide(text)));
    return button;
}

controls::Grid TwoColumns(double first) {
    controls::Grid grid;
    controls::ColumnDefinition left, right;
    left.Width(xaml::GridLength{first, xaml::GridUnitType::Pixel});
    right.Width(xaml::GridLength{1, xaml::GridUnitType::Star});
    grid.ColumnDefinitions().Append(left);
    grid.ColumnDefinitions().Append(right);
    return grid;
}

void WidenDialog(const controls::ContentDialog& dialog) {
    auto sizes = LoadXaml<xaml::ResourceDictionary>(
        L"<ResourceDictionary " + std::wstring(kXmlns) + L" xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml'>"
        L"<x:Double x:Key='ContentDialogMaxWidth'>900</x:Double><x:Double x:Key='ContentDialogMinWidth'>1</x:Double>"
        L"<Thickness x:Key='ContentDialogPadding'>0</Thickness><Thickness x:Key='ContentDialogTitleMargin'>0</Thickness>"
        L"<Thickness x:Key='ContentDialogContentMargin'>0</Thickness></ResourceDictionary>");
    if (sizes) dialog.Resources(sizes);
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
