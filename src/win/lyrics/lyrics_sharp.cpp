#include "lyrics_sharp.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Foundation.h>

#include "../../core/ui/lyrics_sharp.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace comp = winrt::Microsoft::UI::Composition;

constexpr int kMaxDepth = 6;  // from the host's visual to a letter: wrappers, a pronunciation layer, a row, a word

// Apple moves its words by their Offset: the rest of the way to the pixel is a matrix of Ampify's own.
void LayOnPixel(const comp::Visual& visual, float scale) {
    const auto at = visual.Offset();
    const float across = OnPixel(at.x, scale) - at.x;
    const float down = OnPixel(at.y, scale) - at.y;
    const auto now = visual.TransformMatrix();
    if (now.m41 == across && now.m42 == down) return;
    visual.TransformMatrix(winrt::Windows::Foundation::Numerics::make_float4x4_translation(across, down, 0));
}

comp::CompositionSurfaceBrush MaskOf(const comp::SpriteVisual& sprite) {
    auto mask = sprite.Brush().try_as<comp::CompositionMaskBrush>();
    return mask ? mask.Mask().try_as<comp::CompositionSurfaceBrush>() : nullptr;
}

// Shows a word's picture pixel for pixel, or stretched over the word as Apple does when it was drawn for another scale.
void Unstretch(const comp::CompositionSurfaceBrush& brush, const comp::CompositionDrawingSurface& picture,
               const comp::Visual& word, float scale) {
    const auto pixels = picture.SizeInt32();
    const auto size = word.Size();
    const bool fits = DrawnToSize(static_cast<float>(pixels.Width), size.x, scale) &&
                      DrawnToSize(static_cast<float>(pixels.Height), size.y, scale);
    const auto stretch = fits ? comp::CompositionStretch::None : comp::CompositionStretch::Fill;
    const float shown = fits ? 1 / scale : 1.0f;
    if (brush.Stretch() == stretch && brush.Scale().x == shown) return;
    brush.Stretch(stretch);
    brush.HorizontalAlignmentRatio(fits ? 0.0f : 0.5f);
    brush.VerticalAlignmentRatio(fits ? 0.0f : 0.5f);
    brush.Scale({shown, shown});
}

comp::CompositionVisualSurface RowOf(const comp::Visual& visual) {
    auto sprite = visual.try_as<comp::SpriteVisual>();
    auto mask = sprite ? MaskOf(sprite) : nullptr;
    return mask ? mask.Surface().try_as<comp::CompositionVisualSurface>() : nullptr;
}

// Whether `visual` is a word, or a letter of a word Apple emphasises: shown unstretched then.
bool UnstretchPicture(const comp::Visual& visual, float scale) {
    auto sprite = visual.try_as<comp::SpriteVisual>();
    auto mask = sprite ? MaskOf(sprite) : nullptr;
    auto picture = mask ? mask.Surface().try_as<comp::CompositionDrawingSurface>() : nullptr;
    if (picture) Unstretch(mask, picture, sprite, scale);
    return picture != nullptr;
}

// The words of a row being sung: they stand in a hidden container that the row's mask draws. A word Apple emphasises
// holds its letters, which grow and rise on their own: only the word is laid on the pixels.
void SharpenRow(const comp::Visual& source, float scale, bool lifted) {
    auto words = source.try_as<comp::ContainerVisual>();
    if (!words) return;
    for (const comp::Visual& word : words.Children()) {
        UnstretchPicture(word, scale);
        auto holder = word.try_as<comp::ContainerVisual>();
        const bool emphasised = holder && holder.Children().Count() > 0;
        if (!lifted || emphasised) LayOnPixel(word, scale);
        if (!emphasised) continue;
        for (const comp::Visual& letter : holder.Children()) UnstretchPicture(letter, scale);
    }
}

// A layer holds rows being sung, with Apple's glow beside them (left alone), or words drawn plainly. True for the first.
bool SharpenLayer(const comp::Visual& visual, float scale, bool lifted, int depth) {
    if (depth > kMaxDepth) return false;
    if (UnstretchPicture(visual, scale)) {
        LayOnPixel(visual, scale);
        return false;
    }
    auto layer = visual.try_as<comp::ContainerVisual>();
    if (!layer) return false;
    bool rows = false;
    for (const comp::Visual& child : layer.Children()) {
        auto row = RowOf(child);
        if (!row) continue;
        rows = true;
        LayOnPixel(child, scale);
        if (comp::Visual words = row.SourceVisual()) SharpenRow(words, scale, lifted);
    }
    if (rows) return true;
    for (const comp::Visual& child : layer.Children()) rows = SharpenLayer(child, scale, lifted, depth + 1) || rows;
    return rows;
}

}  // namespace

float ScreenScaleOf(const xaml::UIElement& element) {
    xaml::XamlRoot root = element ? element.XamlRoot() : nullptr;
    return root ? static_cast<float>(root.RasterizationScale()) : 1.0f;
}

bool KeepWordsSharp(const xaml::Controls::Border& host, bool lifted) {
    try {
        comp::Visual root = host ? xaml::Hosting::ElementCompositionPreview::GetElementChildVisual(host) : nullptr;
        return root && SharpenLayer(root, ScreenScaleOf(host), lifted, 0);
    } catch (const winrt::hresult_error&) {
        return false;  // Apple closed a word's visual as it drew the line anew: the next look finds the new ones
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
