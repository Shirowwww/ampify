#pragma once

// Private to the files of XamlTreeBackend (xaml_backend.cpp, xaml_properties.cpp, xaml_states.cpp): the namespace
// names they share and the value conversions of xaml_values.cpp. Each of those files opens it with
// `using namespace xaml_detail;` inside ampify::win.

#if defined(AMPIFY_WITH_XAML)

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

#include "xaml_backend.hpp"
#include "../../core/theme/value_codec.hpp"

namespace ampify::win::xaml_detail {

namespace th = ampify::theme;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace animation = xaml::Media::Animation;
namespace primitives = controls::Primitives;
using winrt::Windows::Foundation::IInspectable;
using ColorValue = winrt::Windows::UI::Color;

std::optional<ColorValue> ColorFromText(const std::string& text);
bool IsIconText(const winrt::hstring& text);
std::vector<double> Numbers(const std::string& text, char separator);
std::vector<std::string> Split(const std::string& text, char separator);
std::string FractionText(double number);
std::string ThicknessText(const xaml::Thickness& value);
xaml::DependencyProperty OwnProperty(const xaml::DependencyObject& object, std::string_view property);
// The original of a template root whose margin is its control's ({TemplateBinding Margin}, as in Apple's "···"): a
// local value replaces that binding, so a margin read back and written again froze the copy of a theme's margin.
// Written back, it follows its control's margin again.
inline const th::Value kControlMarginCopy{th::ValueKind::Opaque, "control-margin-copy"};
bool CopiesControlMargin(const xaml::DependencyObject& object);
bool FollowControlMargin(const xaml::DependencyObject& object);
// CharacterSpacing, FontStyle, LineHeight, TextAlignment, TextTrimming and TextWrapping: read and written by
// ReadTextProperty and WriteTextProperty, on a TextBlock (CharacterSpacing and FontStyle on a Control too).
bool IsTextProperty(std::string_view property);
std::optional<th::Value> ReadTextProperty(const xaml::DependencyObject& object, std::string_view property);
bool WriteTextProperty(const xaml::DependencyObject& object, std::string_view property, const th::Value& value);
// A list row's own colours: under the pointer, pressed, and its selection in its three states.
bool IsSelectionBrush(std::string_view property);
// The brush property of a list row behind one of those names.
media::Brush SelectionBrush(const primitives::ListViewItemPresenter& row, std::string_view property);
void SetSelectionBrush(const primitives::ListViewItemPresenter& row, std::string_view property, const media::Brush& brush);
std::string CornerText(const xaml::CornerRadius& value);
// The stretch of an image value's fit; `fallback` for ImageFit::Default.
media::Stretch StretchOf(th::ImageFit fit, media::Stretch fallback);
bool NoNegativeSide(const xaml::Thickness& sides);
// `smooth`: a background, drawn without steps when it goes from one opaque colour to another (gradient_brush.hpp). A text
// or a border takes XAML's own brush only.
media::Brush GradientFrom(const std::string& text, bool smooth = false);
media::Brush AcrylicFrom(const std::string& text);
media::Brush ImageFrom(const std::string& text);
std::string AlignmentText(xaml::HorizontalAlignment value);
std::string AlignmentText(xaml::VerticalAlignment value);
double ParseLength(const std::string& text);
std::string ShortName(const std::string& fullType);
// COM identity: two projections of one object compare equal only through their IUnknown.
inline void* ComIdentity(const winrt::Windows::Foundation::IUnknown& object) {
    return object ? winrt::get_abi(object.as<winrt::Windows::Foundation::IUnknown>()) : nullptr;
}
std::optional<std::uint32_t> ItemPosition(const xaml::DependencyObject& object, std::optional<std::uint32_t> target);
// A ::before or ::after image of a theme (named AmpifyDecorBefore or AmpifyDecorAfter), which Snapshot and the Order
// positions leave out.
bool IsDecor(const xaml::DependencyObject& object);
// A panel whose Children Ampify may add to: not the items host of a list, nor an ItemsRepeater.
bool TakesDecor(const controls::Panel& panel);
// The Image of a decor from "path|Stretch" (theme::Decor::image), named for its place.
controls::Image DecorImageFrom(const std::string& text, th::PseudoElement slot);
// True when the image is still in the panel, moved back first or last if the app's children moved around it.
bool KeepDecorInPlace(const controls::UIElementCollection& children, const xaml::UIElement& image,
                      th::PseudoElement slot);
bool OwnsKey(const xaml::ResourceDictionary& resources, const IInspectable& name);
IInspectable OwnValue(const xaml::ResourceDictionary& resources, const IInspectable& name);
void GiveBackKey(const xaml::ResourceDictionary& resources, const IInspectable& name, const IInspectable& original);
std::string DescribeStates(const xaml::FrameworkElement& element);
void ReadThemeAgain(const xaml::FrameworkElement& element);
// Composition sprites of one colour under the control (its foreground drawn by hand) take the Foreground it has now.
void FollowForegroundInSprites(const controls::Control& control) noexcept;
void ReadPopupsAgain(const xaml::XamlRoot& root) noexcept;

// While it lives, the element's background changes in one frame, without the transition of Apple's template.
class StillBackground {
public:
    explicit StillBackground(const winrt::Microsoft::UI::Xaml::DependencyObject& object);
    ~StillBackground();
    StillBackground(const StillBackground&) = delete;
    StillBackground& operator=(const StillBackground&) = delete;

private:
    winrt::Microsoft::UI::Xaml::DependencyObject m_host{nullptr};
    winrt::Microsoft::UI::Xaml::BrushTransition m_transition{nullptr};
};

}  // namespace ampify::win::xaml_detail

#endif  // AMPIFY_WITH_XAML
