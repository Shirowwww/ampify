// Conversions between the theme engine's value texts and XAML values, shared by the files of XamlTreeBackend
// (xaml_backend.cpp, xaml_properties.cpp, xaml_states.cpp). Declared in xaml_backend_detail.hpp.

#if defined(AMPIFY_WITH_XAML)

#include "xaml_backend.hpp"

#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <set>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Navigation.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/theme/colour_keys.hpp"
#include "../../core/theme/properties.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/ui_render/render_tree.hpp"
#include "../player/apple_properties.hpp"
#include "../theme/glass_brush.hpp"
#include "../theme/gradient_brush.hpp"
#include "../theme/hosted_text_align.hpp"
#include "../sidebar/sidebar_selection.hpp"
#include "../sidebar/user_order.hpp"
#include "tree_search.hpp"
#include "xaml_ending.hpp"
#include "xaml_host.hpp"
#include "xaml_backend_detail.hpp"

namespace ampify::win::xaml_detail {

// `#AARRGGBB` to a colour. Nothing when the text is not that form.
std::optional<ColorValue> ColorFromText(const std::string& text) {
    if (text.size() != 9 || text[0] != '#') return std::nullopt;
    unsigned long packed = std::stoul(text.substr(1), nullptr, 16);
    return ColorValue{static_cast<std::uint8_t>(packed >> 24), static_cast<std::uint8_t>(packed >> 16),
                      static_cast<std::uint8_t>(packed >> 8), static_cast<std::uint8_t>(packed)};
}

// True when the text only holds icon glyphs: private-use characters (U+E000-U+F8FF, planes 15 and 16 as surrogates),
// where Segoe Fluent Icons and Apple's symbol fonts put their icons. Spaces around them do not count.
bool IsIconText(const winrt::hstring& text) {
    bool glyph = false;
    for (wchar_t unit : text) {
        if (unit == L' ') continue;
        bool privateUse = (unit >= 0xE000 && unit <= 0xF8FF) || (unit >= 0xDB80 && unit <= 0xDFFF);
        if (!privateUse) return false;
        glyph = true;
    }
    return glyph;
}

std::vector<double> Numbers(const std::string& text, char separator) {
    std::vector<double> numbers;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(separator, start);
        if (end == std::string::npos) end = text.size();
        numbers.push_back(std::stod(text.substr(start, end - start)));
        start = end + 1;
    }
    return numbers;
}

namespace {

// `file:///C:/...` for a path with '/' separators.
winrt::hstring FileUri(const std::string& path) {
    return winrt::to_hstring("file:///" + path);
}

}  // namespace

std::vector<std::string> Split(const std::string& text, char separator) {
    std::vector<std::string> pieces;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(separator, start);
        if (end == std::string::npos) end = text.size();
        pieces.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return pieces;
}

// Four decimals, as the core writes the points of a value (properties.cpp): a float read back from XAML (0.3f is
// 0.30000001...) then gives the same text as the value the theme asked for.
std::string FractionText(double number) {
    number = std::round(number * 10000) / 10000;
    if (number == 0) number = 0;
    return th::FormatNumber(number);
}

std::string ThicknessText(const xaml::Thickness& value) {
    return th::FormatNumber(value.Left) + "," + th::FormatNumber(value.Top) + "," + th::FormatNumber(value.Right) + "," +
           th::FormatNumber(value.Bottom);
}

namespace {

using Presenter = primitives::ListViewItemPresenter;

// A list row's own brushes, one row each: the theme's name, the property, and how to read and write it.
struct SelectionBrushRow {
    std::string_view name;
    xaml::DependencyProperty (*property)();
    media::Brush (*get)(const Presenter& row);
    void (*set)(const Presenter& row, const media::Brush& brush);
};

constexpr SelectionBrushRow kSelectionBrushes[] = {
    {"PointerOverBackground", &Presenter::PointerOverBackgroundProperty,
     [](const Presenter& row) { return row.PointerOverBackground(); },
     [](const Presenter& row, const media::Brush& brush) { row.PointerOverBackground(brush); }},
    {"PressedBackground", &Presenter::PressedBackgroundProperty,
     [](const Presenter& row) { return row.PressedBackground(); },
     [](const Presenter& row, const media::Brush& brush) { row.PressedBackground(brush); }},
    {"SelectedBackground", &Presenter::SelectedBackgroundProperty,
     [](const Presenter& row) { return row.SelectedBackground(); },
     [](const Presenter& row, const media::Brush& brush) { row.SelectedBackground(brush); }},
    {"SelectedPointerOverBackground", &Presenter::SelectedPointerOverBackgroundProperty,
     [](const Presenter& row) { return row.SelectedPointerOverBackground(); },
     [](const Presenter& row, const media::Brush& brush) { row.SelectedPointerOverBackground(brush); }},
    {"SelectedPressedBackground", &Presenter::SelectedPressedBackgroundProperty,
     [](const Presenter& row) { return row.SelectedPressedBackground(); },
     [](const Presenter& row, const media::Brush& brush) { row.SelectedPressedBackground(brush); }},
};

const SelectionBrushRow* SelectionBrushNamed(std::string_view property) {
    for (const SelectionBrushRow& row : kSelectionBrushes) {
        if (row.name == property) return &row;
    }
    return nullptr;
}

// BorderBrush, Padding, BorderThickness and CornerRadius, on the four kinds of element that carry them.
xaml::DependencyProperty OwnBoxProperty(const xaml::DependencyObject& object, std::string_view property) {
    const bool control = static_cast<bool>(object.try_as<controls::Control>());
    const bool border = static_cast<bool>(object.try_as<controls::Border>());
    const bool grid = static_cast<bool>(object.try_as<controls::Grid>());
    const bool stack = static_cast<bool>(object.try_as<controls::StackPanel>());
    bool brush = property == "BorderBrush", padding = property == "Padding", thickness = property == "BorderThickness";
    if (control) {
        return brush ? controls::Control::BorderBrushProperty() : padding ? controls::Control::PaddingProperty()
               : thickness ? controls::Control::BorderThicknessProperty() : controls::Control::CornerRadiusProperty();
    }
    if (border) {
        return brush ? controls::Border::BorderBrushProperty() : padding ? controls::Border::PaddingProperty()
               : thickness ? controls::Border::BorderThicknessProperty() : controls::Border::CornerRadiusProperty();
    }
    if (grid) {
        return brush ? controls::Grid::BorderBrushProperty() : padding ? controls::Grid::PaddingProperty()
               : thickness ? controls::Grid::BorderThicknessProperty() : controls::Grid::CornerRadiusProperty();
    }
    if (stack) {
        return brush ? controls::StackPanel::BorderBrushProperty() : padding ? controls::StackPanel::PaddingProperty()
               : thickness ? controls::StackPanel::BorderThicknessProperty()
                           : controls::StackPanel::CornerRadiusProperty();
    }
    return nullptr;
}

// The text properties written as the name of an enumeration member (theme::ValueKind::Keyword), indexed by the
// member's value: TextAlignment's Start and End are Left and Right under other names. Empty where no member is.
struct TextEnum {
    std::string_view property;
    std::array<std::string_view, 5> names;
};

constexpr std::array<TextEnum, 4> kTextEnums{{
    {"TextAlignment", {"Center", "Left", "Right", "Justify", "DetectFromContent"}},
    {"TextTrimming", {"None", "CharacterEllipsis", "WordEllipsis", "Clip", ""}},
    {"TextWrapping", {"", "NoWrap", "Wrap", "WrapWholeWords", ""}},
    {"FontStyle", {"Normal", "Oblique", "Italic", "", ""}},
}};

const TextEnum* FindTextEnum(std::string_view property) {
    for (const TextEnum& entry : kTextEnums) {
        if (entry.property == property) return &entry;
    }
    return nullptr;
}

// FontStyle of a Control or a TextBlock, the others of a TextBlock only. Nothing when the element has no such value.
std::optional<std::int32_t> ReadTextEnum(const xaml::DependencyObject& object, std::string_view property) {
    auto text = object.try_as<controls::TextBlock>();
    if (property == "FontStyle") {
        if (auto control = object.try_as<controls::Control>()) return static_cast<std::int32_t>(control.FontStyle());
        if (text) return static_cast<std::int32_t>(text.FontStyle());
        return std::nullopt;
    }
    if (!text) return std::nullopt;
    if (property == "TextAlignment") return static_cast<std::int32_t>(text.TextAlignment());
    if (property == "TextTrimming") return static_cast<std::int32_t>(text.TextTrimming());
    return static_cast<std::int32_t>(text.TextWrapping());
}

bool WriteTextEnum(const xaml::DependencyObject& object, std::string_view property, std::int32_t value) {
    auto text = object.try_as<controls::TextBlock>();
    if (property == "FontStyle") {
        auto style = static_cast<winrt::Windows::UI::Text::FontStyle>(value);
        if (auto control = object.try_as<controls::Control>()) {
            control.FontStyle(style);
            return true;
        }
        if (text) text.FontStyle(style);
        return static_cast<bool>(text);
    }
    if (!text) return false;
    if (property == "TextAlignment") text.TextAlignment(static_cast<xaml::TextAlignment>(value));
    else if (property == "TextTrimming") text.TextTrimming(static_cast<xaml::TextTrimming>(value));
    else text.TextWrapping(static_cast<xaml::TextWrapping>(value));
    return true;
}

// CharacterSpacing and FontStyle on a Control or a TextBlock, the rest of the text properties on a TextBlock.
xaml::DependencyProperty OwnTextProperty(const xaml::DependencyObject& object, std::string_view property) {
    if (object.try_as<controls::Control>()) {
        if (property == "CharacterSpacing") return controls::Control::CharacterSpacingProperty();
        if (property == "FontStyle") return controls::Control::FontStyleProperty();
        return nullptr;
    }
    if (!object.try_as<controls::TextBlock>()) return nullptr;
    if (property == "CharacterSpacing") return controls::TextBlock::CharacterSpacingProperty();
    if (property == "FontStyle") return controls::TextBlock::FontStyleProperty();
    if (property == "LineHeight") return controls::TextBlock::LineHeightProperty();
    if (property == "TextAlignment") return controls::TextBlock::TextAlignmentProperty();
    if (property == "TextTrimming") return controls::TextBlock::TextTrimmingProperty();
    return controls::TextBlock::TextWrappingProperty();
}

}  // namespace

bool IsTextProperty(std::string_view property) {
    return property == "CharacterSpacing" || property == "LineHeight" || FindTextEnum(property) != nullptr;
}

std::optional<th::Value> ReadTextProperty(const xaml::DependencyObject& object, std::string_view property) {
    auto text = object.try_as<controls::TextBlock>();
    if (property == "CharacterSpacing") {
        if (auto control = object.try_as<controls::Control>()) {
            return th::Value{th::ValueKind::Number, std::to_string(control.CharacterSpacing())};
        }
        if (text) return th::Value{th::ValueKind::Number, std::to_string(text.CharacterSpacing())};
        return std::nullopt;
    }
    if (property == "LineHeight") {
        if (text) return th::Value{th::ValueKind::Length, th::FormatNumber(text.LineHeight())};
        return std::nullopt;
    }
    if (property == "TextAlignment") {
        if (controls::Border host = DrawnTextHost(object)) {
            return th::Value{th::ValueKind::Keyword, std::string(HostedTextAlign(host))};
        }
    }
    const TextEnum* entry = FindTextEnum(property);
    std::optional<std::int32_t> member = entry ? ReadTextEnum(object, property) : std::nullopt;
    if (!member || *member < 0 || *member >= static_cast<std::int32_t>(entry->names.size())) return std::nullopt;
    std::string_view name = entry->names[static_cast<size_t>(*member)];
    if (name.empty()) return std::nullopt;
    return th::Value{th::ValueKind::Keyword, std::string(name)};
}

bool WriteTextProperty(const xaml::DependencyObject& object, std::string_view property, const th::Value& value) {
    auto text = object.try_as<controls::TextBlock>();
    if (property == "CharacterSpacing" && value.kind == th::ValueKind::Number) {
        auto spacing = static_cast<std::int32_t>(std::lround(std::stod(value.text)));
        if (auto control = object.try_as<controls::Control>()) {
            control.CharacterSpacing(spacing);
            return true;
        }
        if (text) text.CharacterSpacing(spacing);
        return static_cast<bool>(text);
    }
    if (property == "LineHeight" && value.kind == th::ValueKind::Length) {
        double height = ParseLength(value.text);
        if (!text || !(height >= 0)) return false;  // XAML throws on a negative or NaN height
        text.LineHeight(height);
        return true;
    }
    const TextEnum* entry = FindTextEnum(property);
    if (!entry || value.kind != th::ValueKind::Keyword || value.text.empty()) return false;
    auto member = std::find(entry->names.begin(), entry->names.end(), std::string_view(value.text));
    if (member == entry->names.end()) return false;
    if (property == "TextAlignment") {
        if (controls::Border host = DrawnTextHost(object)) {
            SetHostedTextAlign(host, th::RowAlignOf(value.text));
            return true;
        }
    }
    return WriteTextEnum(object, property, static_cast<std::int32_t>(member - entry->names.begin()));
}

// The dependency property behind a theme property on this element, checked in the same order as ReadRaw and WriteRaw.
// Null for a property that is not one value on the element (a transform, the order, an attached Grid value).
xaml::DependencyProperty OwnProperty(const xaml::DependencyObject& object, std::string_view property) {
    if (IsAppleProperty(property)) return AppleProperty(object, property);
    const bool control = static_cast<bool>(object.try_as<controls::Control>());
    const bool text = static_cast<bool>(object.try_as<controls::TextBlock>());
    if (property == "Background") {
        if (control) return controls::Control::BackgroundProperty();
        if (object.try_as<controls::Panel>()) return controls::Panel::BackgroundProperty();
        if (object.try_as<controls::Border>()) return controls::Border::BackgroundProperty();
    } else if (property == "Foreground") {
        if (control) return controls::Control::ForegroundProperty();
        if (text) return controls::TextBlock::ForegroundProperty();
        if (object.try_as<controls::IconElement>()) return controls::IconElement::ForegroundProperty();
        if (object.try_as<controls::ContentPresenter>()) return controls::ContentPresenter::ForegroundProperty();
    } else if (const SelectionBrushRow* row = SelectionBrushNamed(property)) {
        return object.try_as<primitives::ListViewItemPresenter>() ? row->property() : nullptr;
    } else if (property == "BorderBrush" || property == "Padding" || property == "BorderThickness" ||
               property == "CornerRadius") {
        return OwnBoxProperty(object, property);
    } else if (property == "FontSize" || property == "FontFamily" || property == "FontWeight") {
        bool size = property == "FontSize", family = property == "FontFamily";
        if (control) {
            return size ? controls::Control::FontSizeProperty() : family ? controls::Control::FontFamilyProperty()
                                                                         : controls::Control::FontWeightProperty();
        }
        if (text) {
            return size ? controls::TextBlock::FontSizeProperty() : family ? controls::TextBlock::FontFamilyProperty()
                                                                           : controls::TextBlock::FontWeightProperty();
        }
    } else if (IsTextProperty(property)) {
        return OwnTextProperty(object, property);
    } else if (object.try_as<xaml::FrameworkElement>()) {
        if (property == "Margin") return xaml::FrameworkElement::MarginProperty();
        if (property == "Width") return xaml::FrameworkElement::WidthProperty();
        if (property == "Height") return xaml::FrameworkElement::HeightProperty();
        if (property == "MinWidth") return xaml::FrameworkElement::MinWidthProperty();
        if (property == "MaxWidth") return xaml::FrameworkElement::MaxWidthProperty();
        if (property == "MinHeight") return xaml::FrameworkElement::MinHeightProperty();
        if (property == "MaxHeight") return xaml::FrameworkElement::MaxHeightProperty();
        if (property == "Opacity") return xaml::UIElement::OpacityProperty();
        if (property == "Visibility") return xaml::UIElement::VisibilityProperty();
        // Inherited: read after an ancestor was flipped, the child's direction was the theme's, and putting it back
        // froze the theme's mirror on every theme that followed.
        if (property == "FlowDirection") return xaml::FrameworkElement::FlowDirectionProperty();
        if (property == "RequestedTheme") return xaml::FrameworkElement::RequestedThemeProperty();
    }
    return nullptr;
}

bool IsSelectionBrush(std::string_view property) {
    return SelectionBrushNamed(property) != nullptr;
}

media::Brush SelectionBrush(const primitives::ListViewItemPresenter& row, std::string_view property) {
    const SelectionBrushRow* known = SelectionBrushNamed(property);
    return known ? known->get(row) : nullptr;
}

void SetSelectionBrush(const primitives::ListViewItemPresenter& row, std::string_view property, const media::Brush& brush) {
    if (const SelectionBrushRow* known = SelectionBrushNamed(property)) known->set(row, brush);
}

std::string CornerText(const xaml::CornerRadius& value) {
    return th::EncodeCorners({value.TopLeft, value.TopRight, value.BottomRight, value.BottomLeft});
}

media::Stretch StretchOf(th::ImageFit fit, media::Stretch fallback) {
    switch (fit) {
        case th::ImageFit::Fill: return media::Stretch::Fill;
        case th::ImageFit::Uniform: return media::Stretch::Uniform;
        case th::ImageFit::UniformToFill: return media::Stretch::UniformToFill;
        case th::ImageFit::Default: break;
    }
    return fallback;
}

// A theme template's Border takes the control's Padding and BorderThickness and refuses a negative side at the next
// layout, where WinUI stops Apple Music instead of throwing. The search box's own buttons have a padding of 0,0,-2,0.
bool NoNegativeSide(const xaml::Thickness& sides) {
    return sides.Left >= 0 && sides.Top >= 0 && sides.Right >= 0 && sides.Bottom >= 0;  // false for NaN too
}

// "x1,y1,x2,y2;#AARRGGBB@offset;..." (theme::ValueKind::Gradient) to a LinearGradientBrush. Null for another text.
media::Brush GradientFrom(const std::string& text, bool smooth) {
    std::vector<std::string> parts = Split(text, ';');
    if (parts.size() < 3) return nullptr;
    std::vector<double> points = Numbers(parts[0], ',');
    if (points.size() != 4) return nullptr;

    std::vector<GradientStopLook> stops;
    media::LinearGradientBrush brush;
    brush.StartPoint(winrt::Windows::Foundation::Point{static_cast<float>(points[0]), static_cast<float>(points[1])});
    brush.EndPoint(winrt::Windows::Foundation::Point{static_cast<float>(points[2]), static_cast<float>(points[3])});
    for (size_t i = 1; i < parts.size(); i++) {
        size_t at = parts[i].find('@');
        if (at == std::string::npos) return nullptr;
        std::optional<ColorValue> color = ColorFromText(parts[i].substr(0, at));
        if (!color) return nullptr;
        media::GradientStop stop;
        stop.Color(*color);
        stop.Offset(std::stod(parts[i].substr(at + 1)));
        stops.push_back({*color, static_cast<float>(stop.Offset())});
        brush.GradientStops().Append(stop);
    }
    if (smooth && stops.size() == 2 && stops[0].colour.A == 255 && stops[1].colour.A == 255 &&
        SmoothGradientsDrawn()) {
        return SmoothGradientBrush({points[0], points[1], points[2], points[3]}, stops[0], stops[1], text);
    }
    return brush;
}

// "#AARRGGBB;opacity" (theme::ValueKind::Acrylic) to the in-app AcrylicBrush of WinUI 3. Null for another text.
media::Brush AcrylicFrom(const std::string& text) {
    std::vector<std::string> parts = Split(text, ';');
    if (parts.size() != 2 && parts.size() != 3) return nullptr;
    std::optional<ColorValue> tint = ColorFromText(parts[0]);
    if (!tint) return nullptr;
    if (parts.size() == 3) {
        // "glass,blur,saturation[,radius]" (theme::kLiquidGlass): Ampify's liquid glass.
        std::vector<std::string> glass = Split(parts[2], ',');
        if ((glass.size() != 3 && glass.size() != 4) || glass[0] != th::kLiquidGlass) return nullptr;
        GlassLook look{*tint, std::stod(parts[1]), std::stod(glass[1]), std::stod(glass[2])};
        if (glass.size() == 4) look.radius = std::stod(glass[3]);
        return LiquidGlassBrush(look, text);
    }
    media::AcrylicBrush acrylic;
    acrylic.TintColor(*tint);
    acrylic.TintOpacity(std::stod(parts[1]));
    acrylic.FallbackColor(*tint);  // shown when Windows turns the effect off (transparency off, battery saver)
    return acrylic;
}

// "path|Stretch" (theme::ValueKind::Image, the stretch optional) to an ImageBrush on the file.
media::Brush ImageFrom(const std::string& text) {
    const th::ImageRef ref = th::DecodeImage(text);
    media::ImageBrush image;
    image.ImageSource(media::Imaging::BitmapImage(winrt::Windows::Foundation::Uri(FileUri(ref.path))));
    if (ref.fit != th::ImageFit::Default) image.Stretch(StretchOf(ref.fit, image.Stretch()));
    return image;
}

std::string AlignmentText(xaml::HorizontalAlignment value) {
    switch (value) {
        case xaml::HorizontalAlignment::Left: return "Left";
        case xaml::HorizontalAlignment::Center: return "Center";
        case xaml::HorizontalAlignment::Right: return "Right";
        default: return "Stretch";
    }
}

std::string AlignmentText(xaml::VerticalAlignment value) {
    switch (value) {
        case xaml::VerticalAlignment::Top: return "Top";
        case xaml::VerticalAlignment::Center: return "Center";
        case xaml::VerticalAlignment::Bottom: return "Bottom";
        default: return "Stretch";
    }
}

double ParseLength(const std::string& text) {
    if (text == "NaN") return std::numeric_limits<double>::quiet_NaN();
    return std::stod(text);
}

std::string ShortName(const std::string& fullType) {
    size_t dot = fullType.rfind('.');
    return dot == std::string::npos ? fullType : fullType.substr(dot + 1);
}

namespace {

using Inspectables = winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable>;

using Groups = std::vector<controls::NavigationViewItem>;

// The entry as the sidebar shows it: itself, or what the sidebar made from it.
controls::NavigationViewItemBase ShownEntry(const controls::NavigationView& navigation,
                                            const winrt::Windows::Foundation::IInspectable& entry) {
    auto shown = entry.try_as<controls::NavigationViewItemBase>();
    return shown ? shown : navigation.ContainerFromMenuItem(entry).try_as<controls::NavigationViewItemBase>();
}

// The entry's name, which outlives Apple Music building its sidebar again. Empty when it has none.
std::string EntryKey(const controls::NavigationViewItemBase& shown) {
    if (!shown) return {};
    std::string key = winrt::to_string(shown.Name());
    return key.empty() ? winrt::to_string(xaml::Automation::AutomationProperties::GetAutomationId(shown)) : key;
}

// The entries of a list that are open, or closed.
void CollectGroups(const controls::NavigationView& navigation, const Inspectables& items, bool open, Groups& groups) {
    if (!items) return;
    for (const auto& entry : items) {
        auto group = ShownEntry(navigation, entry).try_as<controls::NavigationViewItem>();
        if (group && group.IsExpanded() == open) groups.push_back(group);
    }
}

// The sidebar's own groups (Library, Playlists): the open ones, or the closed ones.
Groups OuterGroups(const controls::NavigationView& navigation, bool open) noexcept {
    try {
        Groups groups;
        CollectGroups(navigation, navigation.MenuItems(), open, groups);
        CollectGroups(navigation, navigation.MenuItemsSource().try_as<Inspectables>(), open, groups);
        return groups;
    } catch (...) {
        return {};  // the sidebar left the window meanwhile
    }
}

// The groups inside `outer` (Library's pins): the open ones, or the closed ones.
Groups InnerGroups(const controls::NavigationView& navigation, const Groups& outer, bool open) noexcept {
    try {
        Groups groups;
        for (const auto& group : outer) {
            CollectGroups(navigation, group.MenuItems(), open, groups);
            CollectGroups(navigation, group.MenuItemsSource().try_as<Inspectables>(), open, groups);
        }
        return groups;
    } catch (...) {
        return {};
    }
}

void ExpandAll(const Groups& groups, bool open) {
    for (const auto& group : groups) {
        try {
            group.IsExpanded(open);
        } catch (...) {
            // The sidebar was built again meanwhile: the others still go on.
        }
    }
}

// The groups are closed and opened again after the moves of a pass. Interface thread only.
struct MoveRound {
    bool waiting = false;
    int turn = 0;  // a move ends the round under way: the next one takes over what it left closed
    std::set<std::string> toOpen;  // by name: Apple Music may build its sidebar again before they open
    winrt::Windows::Foundation::IInspectable selected;  // taken off by the first move, given back at the end
};

MoveRound& Round() {
    static auto& round = *new MoveRound();  // never destroyed: XAML is gone when the process ends
    return round;
}

// `step` after the layout, or now when the interface takes nothing more; not at all once another round took over.
template <typename Step>
void NextInRound(const controls::NavigationView& navigation, Step step) {
    auto next = [turn = Round().turn, step] {
        if (turn == Round().turn) step();
    };
    if (!TryEnqueueUi(navigation.DispatcherQueue(), winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                      next)) {
        next();
    }
}

void CloseForNow(const Groups& groups) {
    for (const auto& group : groups) {
        if (const std::string key = EntryKey(group); !key.empty()) Round().toOpen.insert(key);
    }
    ExpandAll(groups, false);
}

void OpenAgain(Groups groups) {
    std::erase_if(groups, [](const auto& group) { return !Round().toOpen.contains(EntryKey(group)); });
    ExpandAll(groups, true);
}

// The open groups inside `outer()`, closed and opened again, then `done`.
template <typename Outer, typename Step>
void RefillInnerGroups(const controls::NavigationView& navigation, Outer outer, Step done) {
    CloseForNow(InnerGroups(navigation, outer(), true));
    NextInRound(navigation, [navigation, outer, done] {
        OpenAgain(InnerGroups(navigation, outer(), false));
        NextInRound(navigation, [done] {
            Round().toOpen.clear();
            done();
        });
    });
}

// A group closed when the sidebar moved empties the open ones inside it as the user opens it, however long after:
// they are filled again then, once. Known by address alone, so the sidebar's own event does not keep its items.
void RefillClosedGroupsOnceOpened(const controls::NavigationView& navigation) {
    // Never destroyed: XAML is gone when the process ends. One sidebar, so a new move takes the place of the last.
    static auto& watch = *new controls::NavigationView::Expanding_revoker();
    auto closed = std::make_shared<std::set<void*>>();
    for (const auto& group : OuterGroups(navigation, false)) closed->insert(winrt::get_abi(group));
    using ExpandingArgs = controls::NavigationViewItemExpandingEventArgs;
    watch = navigation.Expanding(
        winrt::auto_revoke, [closed](controls::NavigationView const& sender, ExpandingArgs const& args) noexcept {
            try {
                auto group = args.ExpandingItemContainer().try_as<controls::NavigationViewItem>();
                if (!group || closed->erase(winrt::get_abi(group)) == 0) return;
                NextInRound(sender, [sender, group] {
                    RefillInnerGroups(sender, [group] { return Groups{group}; }, [] {});
                });
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
}

// The page selected before the moves, unless another was chosen meanwhile. WinUI finds it only once its group is
// filled, and opens the group that holds it: those the user had closed close again.
void GiveSelectionBack(const controls::NavigationView& navigation) noexcept {
    try {
        const auto selected = std::exchange(Round().selected, nullptr);
        if (!selected || navigation.SelectedItem()) return;
        const Groups closed = OuterGroups(navigation, false);
        const Groups closedInside = InnerGroups(navigation, OuterGroups(navigation, true), false);
        SelectWithoutNavigating(navigation, selected);
        ExpandAll(closedInside, false);
        ExpandAll(closed, false);
    } catch (...) {
        // The sidebar left the window meanwhile: there is no selection to give back.
    }
}

// WinUI shows a moved group open but without its entries until it is closed and opened again. Each step waits for the
// layout of the one before. Opening a group empties the ones inside it the same way: they go second, once it is open.
void RefillGroupsAfterMove(const controls::NavigationView& navigation) {
    ++Round().turn;
    if (Round().waiting) return;
    Round().waiting = TryEnqueueUi(
        navigation.DispatcherQueue(), winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [navigation] {
            Round().waiting = false;
            CloseForNow(OuterGroups(navigation, true));
            NextInRound(navigation, [navigation] {
                OpenAgain(OuterGroups(navigation, false));
                NextInRound(navigation, [navigation] {
                    RefillInnerGroups(navigation, [navigation] { return OuterGroups(navigation, true); }, [navigation] {
                        GiveSelectionBack(navigation);
                        RefillClosedGroupsOnceOpened(navigation);
                    });
                });
            });
        });
    if (!Round().waiting) GiveSelectionBack(navigation);
}

// Reads where `item` sits in `items`, or moves it to `target` first. WinUI knows the page selected by its position: left
// in place, the selection went to the entry that came there. It is taken off for the move (GiveSelectionBack).
std::optional<std::uint32_t> MoveMenuItem(const controls::NavigationView& navigation, const Inspectables& items,
                                          const winrt::Windows::Foundation::IInspectable& item,
                                          std::optional<std::uint32_t> target) {
    std::uint32_t index = 0;
    if (!items || !item || !items.IndexOf(item, index)) return std::nullopt;
    if (!target || *target == index) return index;
    if (*target >= items.Size()) return std::nullopt;
    std::vector<std::string> keys;  // Apple's order, for "Apple's order" on the settings page
    for (const auto& entry : items) {
        if (std::string key = EntryKey(ShownEntry(navigation, entry)); !key.empty()) keys.push_back(key);
    }
    NoteSidebarOrder(keys);
    if (auto selected = navigation.SelectedItem()) {
        Round().selected = selected;
        navigation.SelectedItem(nullptr);
    }
    items.RemoveAt(index);
    items.InsertAt(*target, item);
    // A source that does not tell the list it changed is given again, so the sidebar shows the new order.
    using Observed = winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable>;
    if (winrt::get_abi(items) == winrt::get_abi(navigation.MenuItemsSource().try_as<Inspectables>()) &&
        !items.try_as<Observed>()) {
        auto source = navigation.MenuItemsSource();
        navigation.MenuItemsSource(nullptr);
        navigation.MenuItemsSource(source);
    }
    RefillGroupsAfterMove(navigation);
    return *target;
}

}  // namespace

// The position of `object` in the list that holds it (theme::kOrderProperty): for a NavigationViewItem, the MenuItems
// of the nearest NavigationView, or its MenuItemsSource when the sidebar is filled from one (Apple Music's is); else
// the Children of its direct parent Panel (not an ItemsRepeater, which manages its own). With `target`, it moves there
// first. Nothing for footer items or a source that is not a list of objects.
std::optional<std::uint32_t> ItemPosition(const xaml::DependencyObject& object, std::optional<std::uint32_t> target) {
    if (object.try_as<controls::NavigationViewItemBase>()) {
        for (xaml::DependencyObject parent = media::VisualTreeHelper::GetParent(object); parent;
             parent = media::VisualTreeHelper::GetParent(parent)) {
            auto navigation = parent.try_as<controls::NavigationView>();
            if (!navigation) continue;
            if (auto shown = MoveMenuItem(navigation, navigation.MenuItems(), object, target)) return shown;
            auto source = navigation.MenuItemsSource().try_as<Inspectables>();
            return MoveMenuItem(navigation, source, navigation.MenuItemFromContainer(object.as<xaml::UIElement>()),
                                target);
        }
        return std::nullopt;
    }

    xaml::DependencyObject parent = media::VisualTreeHelper::GetParent(object);
    if (!parent) return std::nullopt;
    auto panel = parent.try_as<controls::Panel>();
    auto element = object.try_as<xaml::UIElement>();
    if (!panel || !element || parent.try_as<controls::ItemsRepeater>()) return std::nullopt;
    auto children = panel.Children();
    std::uint32_t index = 0;
    if (!children.IndexOf(element, index)) return std::nullopt;
    // A ::before or ::after image does not count: the theme's positions are among Apple Music's own children.
    std::vector<std::uint32_t> own;
    for (std::uint32_t i = 0; i < children.Size(); i++) {
        if (!IsDecor(children.GetAt(i))) own.push_back(i);
    }
    auto position = static_cast<std::uint32_t>(std::find(own.begin(), own.end(), index) - own.begin());
    if (!target) return position;
    if (*target >= own.size()) return std::nullopt;
    children.Move(index, own[*target]);
    return *target;
}

namespace {

// The ::before and ::after images carry these names (DecorImageFrom), so the walk and the positions can leave them out.
constexpr std::wstring_view kDecorPrefix = L"AmpifyDecor";

}  // namespace

bool IsDecor(const xaml::DependencyObject& object) {
    auto element = object.try_as<xaml::FrameworkElement>();
    return element && std::wstring_view(element.Name()).starts_with(kDecorPrefix);
}

bool TakesDecor(const controls::Panel& panel) {
    return panel && !panel.IsItemsHost() && !panel.try_as<controls::ItemsRepeater>();
}

// BitmapImage plays an animated GIF in an Image, which an ImageBrush would show still. The image never takes the
// pointer and stays out of the accessibility tree: it is decoration.
controls::Image DecorImageFrom(const std::string& text, th::PseudoElement slot) {
    const th::ImageRef ref = th::DecodeImage(text);
    media::Imaging::BitmapImage bitmap;
    bitmap.AutoPlay(true);
    bitmap.UriSource(winrt::Windows::Foundation::Uri(FileUri(ref.path)));
    controls::Image image;
    image.Name(slot == th::PseudoElement::Before ? L"AmpifyDecorBefore" : L"AmpifyDecorAfter");
    image.IsHitTestVisible(false);
    image.Stretch(StretchOf(ref.fit, media::Stretch::Uniform));
    xaml::Automation::AutomationProperties::SetAccessibilityView(image, xaml::Automation::Peers::AccessibilityView::Raw);
    image.Source(bitmap);
    return image;
}

bool KeepDecorInPlace(const controls::UIElementCollection& children, const xaml::UIElement& image,
                      th::PseudoElement slot) {
    std::uint32_t index = 0;
    if (!children.IndexOf(image, index)) return false;
    std::uint32_t wanted = slot == th::PseudoElement::Before ? 0 : children.Size() - 1;
    if (index != wanted) children.Move(index, wanted);
    return true;
}

// True when the key is in the dictionary itself, not only in its merged or theme dictionaries (HasKey looks there too).
bool OwnsKey(const xaml::ResourceDictionary& resources, const IInspectable& name) {
    for (const auto& pair : resources) {
        if (pair.Key() == name) return true;
        auto a = pair.Key().try_as<winrt::Windows::Foundation::IReference<winrt::hstring>>();
        auto b = name.try_as<winrt::Windows::Foundation::IReference<winrt::hstring>>();
        if (a && b && a.Value() == b.Value()) return true;
    }
    return false;
}

// What a control's own resources hold for the key, null when they do not. HasKey and Lookup also find the application's
// value: given back to the control as its own, it hid the one Apple sets on a parent (shuffle stayed white).
IInspectable OwnValue(const xaml::ResourceDictionary& resources, const IInspectable& name) {
    return OwnsKey(resources, name) ? resources.Lookup(name) : nullptr;
}

// Puts back what OwnValue gave before a theme wrote the key.
void GiveBackKey(const xaml::ResourceDictionary& resources, const IInspectable& name, const IInspectable& original) {
    if (original) {
        resources.Insert(name, original);
    } else if (OwnsKey(resources, name)) {
        resources.Remove(name);
    }
}

namespace {

// What a state writes, as the element's property and, for a colour animation, the brush's own property:
// "(Border.Background).(SolidColorBrush.Color)" is {"Background", "Color"}; "Background" and "(Grid.Background)" are
// {"Background", ""}.
struct StatePath {
    std::string property;
    std::string sub;
};

StatePath SplitStatePath(const winrt::hstring& path) {
    std::vector<std::string> segments{""};
    int depth = 0;
    for (char c : Utf8(path)) {
        if (c == '(') depth++;
        else if (c == ')') depth--;
        else if (c == '.' && depth == 0) segments.emplace_back();
        else segments.back() += c;
    }
    for (std::string& segment : segments) {
        size_t dot = segment.rfind('.');  // "Border.Background" inside parentheses: the owner type, then the property
        if (dot != std::string::npos) segment = segment.substr(dot + 1);
    }
    return {segments[0], segments.size() > 1 ? segments[1] : std::string()};
}

std::string StatePathText(const StatePath& path) {
    return path.sub.empty() ? path.property : path.property + "." + path.sub;
}

}  // namespace

// For the inspector: the states an element's visual state groups hold and what each one writes, such as
// "CommonStates: PointerOver (Root.Background), Pressed (Root.Background, Content.Foreground)". A theme author sees
// which properties Apple Music changes under the pointer, while pressed, checked or selected.
std::string DescribeStates(const xaml::FrameworkElement& element) {
    std::string text;
    for (const xaml::VisualStateGroup& group : xaml::VisualStateManager::GetVisualStateGroups(element)) {
        std::string states;
        for (const xaml::VisualState& state : group.States()) {
            std::string writes;
            auto add = [&](const std::string& target, const StatePath& path) {
                writes += (writes.empty() ? "" : ", ") + target + "." + StatePathText(path);
            };
            for (const xaml::SetterBase& base : state.Setters()) {
                auto setter = base.try_as<xaml::Setter>();
                if (!setter || !setter.Target() || !setter.Target().Path()) continue;
                IInspectable aim = setter.Target().Target();
                std::string target;
                if (auto object = aim.try_as<xaml::FrameworkElement>()) {
                    target = object.Name().empty() ? ShortName(Utf8(winrt::get_class_name(object))) : Utf8(object.Name());
                } else {
                    target = Utf8(winrt::unbox_value_or<winrt::hstring>(aim, L"?"));
                }
                add(target, SplitStatePath(setter.Target().Path().Path()));
            }
            if (animation::Storyboard board = state.Storyboard()) {
                for (const animation::Timeline& child : board.Children()) {
                    add(Utf8(animation::Storyboard::GetTargetName(child)),
                        SplitStatePath(animation::Storyboard::GetTargetProperty(child)));
                }
            }
            if (writes.empty()) continue;
            states += (states.empty() ? "" : ", ") + Utf8(state.Name()) + " (" + writes + ")";
        }
        if (states.empty()) continue;
        text += (text.empty() ? "" : "; ") + Utf8(group.Name()) + ": " + states;
    }
    return text;
}

// An element's {ThemeResource} brushes are resolved when it is first shown, and again on a change of mode: the other
// mode for a moment, then the one it had, makes this element alone read them again. Nothing is drawn in between.
// Doing it for the whole window stopped Apple Music for half a second.
void ReadThemeAgain(const xaml::FrameworkElement& element) {
    xaml::ElementTheme requested = element.RequestedTheme();
    bool dark = element.ActualTheme() == xaml::ElementTheme::Dark;
    element.RequestedTheme(dark ? xaml::ElementTheme::Light : xaml::ElementTheme::Dark);
    element.RequestedTheme(requested);
}

// The open popups (Ampify's pages and panels, Apple Music's menus) are not under the window's content, so a change of
// mode there does not reach them: without this, a page kept the accent of the theme before.
// A popup that closes meanwhile is skipped: the change of mode and the caption still go through.
void ReadPopupsAgain(const xaml::XamlRoot& root) noexcept {
    try {
        if (!root) return;
        for (const primitives::Popup& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
            try {
                if (auto child = popup.Child().try_as<xaml::FrameworkElement>()) ReadThemeAgain(child);
            } catch (...) {
                // Nothing may escape into Apple Music's XAML frame.
            }
        }
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

namespace {

namespace comp = winrt::Microsoft::UI::Composition;
using Colour = winrt::Windows::UI::Color;
using Brushes = std::vector<comp::CompositionColorBrush>;

// A control's own sprites hang a few levels down: BouncyBarControl > Grid#barsGrid > Canvas#bar0Host.
constexpr int kSpriteDepth = 3;

void AddBrush(const comp::CompositionBrush& brush, Brushes& found) {
    if (auto plain = brush ? brush.try_as<comp::CompositionColorBrush>() : nullptr) found.push_back(plain);
}

void AddShapeBrushes(const comp::CompositionShape& shape, Brushes& found) {
    if (auto sprite = shape.try_as<comp::CompositionSpriteShape>()) {
        AddBrush(sprite.FillBrush(), found);
        AddBrush(sprite.StrokeBrush(), found);
    } else if (auto group = shape.try_as<comp::CompositionContainerShape>()) {
        for (const comp::CompositionShape& child : group.Shapes()) AddShapeBrushes(child, found);
    }
}

// The bars are a ShapeVisual of sprite shapes; a plain SpriteVisual and nested visuals are taken the same way.
void AddVisualBrushes(const comp::Visual& visual, Brushes& found) {
    if (auto sprite = visual.try_as<comp::SpriteVisual>()) AddBrush(sprite.Brush(), found);
    if (auto shapes = visual.try_as<comp::ShapeVisual>()) {
        for (const comp::CompositionShape& shape : shapes.Shapes()) AddShapeBrushes(shape, found);
    }
    if (auto container = visual.try_as<comp::ContainerVisual>()) {
        for (const comp::Visual& child : container.Children()) AddVisualBrushes(child, found);
    }
}

void AddOwnVisualBrushes(const xaml::DependencyObject& element, Brushes& found) {
    if (auto ui = element.try_as<xaml::UIElement>()) {
        if (comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementChildVisual(ui)) {
            AddVisualBrushes(visual, found);
        }
    }
}

void AddChildVisualBrushes(const xaml::DependencyObject& element, int depth, Brushes& found) {
    AddOwnVisualBrushes(element, found);
    VisitDepthFirst(element, depth, [&](const xaml::DependencyObject& node) {
        AddOwnVisualBrushes(node, found);
        return TreeStep::Into;
    });
}

}  // namespace

// Apple's now-playing bars are composition sprites painted from their control's Foreground once, when built: a row
// built before a new song's accent came kept the colour before, whatever Foreground said after. Sprites of one colour
// are the control's foreground drawn by hand: they take the one it has now. Several colours are a drawing: left alone.
void FollowForegroundInSprites(const controls::Control& control) noexcept {
    try {
        auto now = control.Foreground().try_as<media::SolidColorBrush>();
        if (!now) return;
        Brushes found;
        AddChildVisualBrushes(control, kSpriteDepth, found);
        if (found.empty()) return;
        Colour drawn = found.front().Color();
        bool single = std::all_of(found.begin(), found.end(),
                                  [&](const comp::CompositionColorBrush& brush) { return brush.Color() == drawn; });
        if (!single || drawn == now.Color()) return;
        for (const comp::CompositionColorBrush& brush : found) brush.Color(now.Color());
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

namespace {

// The control whose template `object` is the root of: its visual parent, of which it is the only child.
controls::Control TemplatedControl(const xaml::DependencyObject& object) {
    auto control = media::VisualTreeHelper::GetParent(object).try_as<controls::Control>();
    if (!control || media::VisualTreeHelper::GetChildrenCount(control) != 1) return nullptr;
    return media::VisualTreeHelper::GetChild(control, 0) == object ? control : nullptr;
}

}  // namespace

// The same non-zero margin as its control: a zero margin on both is too common to tell a copy from a coincidence.
bool CopiesControlMargin(const xaml::DependencyObject& object) {
    auto root = object.try_as<xaml::FrameworkElement>();
    controls::Control control = root ? TemplatedControl(object) : nullptr;
    if (!control) return false;
    const xaml::Thickness margin = control.Margin();
    const bool zero = margin.Left == 0 && margin.Top == 0 && margin.Right == 0 && margin.Bottom == 0;
    return !zero && root.Margin() == margin;
}

// What {TemplateBinding Margin} did, as a binding to the templated parent: it follows the control's margin again.
bool FollowControlMargin(const xaml::DependencyObject& object) {
    auto root = object.try_as<xaml::FrameworkElement>();
    if (!root) return false;
    xaml::Data::Binding binding;
    xaml::Data::RelativeSource parent;
    parent.Mode(xaml::Data::RelativeSourceMode::TemplatedParent);
    binding.RelativeSource(parent);
    binding.Path(xaml::PropertyPath(L"Margin"));
    root.SetBinding(xaml::FrameworkElement::MarginProperty(), binding);
    return true;
}

}  // namespace ampify::win::xaml_detail

#endif  // AMPIFY_WITH_XAML
