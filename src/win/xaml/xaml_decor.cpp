// ::before and ::after: the images and bars a theme puts into a panel.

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

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Navigation.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "../../core/ui/color_extract.hpp"
#include "../../core/theme/animation.hpp"
#include "../../core/theme/colour_keys.hpp"
#include "../../core/theme/properties.hpp"
#include "../../core/theme/selector.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/ui_render/render_tree.hpp"
#include "../sidebar/sidebar_hover.hpp"
#include "xaml_host.hpp"
#include "xaml_backend_detail.hpp"

namespace ampify::win {

using namespace xaml_detail;

namespace {

// A decor whose animation turns it: a rotation track in its `animation`.
bool DecorTurns(const theme::Decor& decor) {
    for (const auto& [property, value] : decor.properties) {
        if (property != "Animation") continue;
        std::optional<std::vector<theme::Animation>> animations = theme::DecodeAnimations(value.text);
        if (!animations) continue;
        for (const theme::Animation& animation : *animations) {
            for (const theme::AnimationTrack& track : animation.tracks) {
                if (track.channel == theme::AnimationTrack::Channel::Rotation) return true;
            }
        }
    }
    return false;
}

// A turning artwork is a square on its panel's diagonal, centred on it: drawn the panel's size, its corners showed as
// it turned (09/11), whatever its scale. Negative margins give it that room without the panel clipping it, and follow
// the panel's size: the margin depends on the panel only, so setting it settles at once.
void KeepSquareOnDiagonal(const xaml::FrameworkElement& decor) {
    decor.SizeChanged([](IInspectable const& sender, xaml::SizeChangedEventArgs const&) noexcept {
        try {
            auto element = sender.as<xaml::FrameworkElement>();
            auto panel = media::VisualTreeHelper::GetParent(element).try_as<xaml::FrameworkElement>();
            if (!panel || panel.ActualWidth() <= 0 || panel.ActualHeight() <= 0) return;
            const double side = std::ceil(std::hypot(panel.ActualWidth(), panel.ActualHeight()));
            const double x = -(side - panel.ActualWidth()) / 2;
            const double y = -(side - panel.ActualHeight()) / 2;
            const xaml::Thickness margin{x, y, x, y};
            if (element.Margin() != margin) element.Margin(margin);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

// The same picture and the same declarations, only their values changed (not the animation): updated in place, the
// element keeps its transition. Bars count as the same picture across a width (thin, thick) alone.
bool SameDecorPicture(const theme::Decor& before, const theme::Decor& after) {
    std::optional<theme::BarsContent> barsBefore = theme::ReadBarsContent(before.image);
    std::optional<theme::BarsContent> barsAfter = theme::ReadBarsContent(after.image);
    if (barsBefore && barsAfter) {
        barsAfter->thick = barsBefore->thick;
        if (*barsBefore != *barsAfter) return false;
    } else if (before.image != after.image) {
        return false;
    }
    if (before.properties.size() != after.properties.size()) return false;
    for (size_t i = 0; i < before.properties.size(); i++) {
        const auto& [name, value] = before.properties[i];
        if (name != after.properties[i].first) return false;
        if (name == "Animation" && value != after.properties[i].second) return false;
    }
    return true;
}

bool Blurs(const theme::Decor& decor) {
    return std::any_of(decor.properties.begin(), decor.properties.end(),
                       [](const auto& property) { return property.first == "Blur"; });
}

controls::Grid DecorGrid() {
    controls::Grid grid;
    grid.IsHitTestVisible(false);
    xaml::Automation::AutomationProperties::SetAccessibilityView(grid, xaml::Automation::Peers::AccessibilityView::Raw);
    return grid;
}

}  // namespace

// A panel that refuses a child (a sealed collection, a decode the app refuses) costs only its own image.
theme::DecorChange XamlTreeBackend::SetDecor(theme::NodeId id, theme::PseudoElement slot, const theme::Decor* decor) {
    if (*m_closed) return theme::DecorChange::Refused;
    try {
        return decor ? PlaceDecor(id, slot, *decor) : RemoveDecor(id, slot);
    } catch (...) {
        return theme::DecorChange::Refused;
    }
}

// A changed decor gets a new Image where the old one stood (Children.SetAt): no value of the old one (a width the
// rule no longer gives, a running animation) is left behind, and the panel never holds two.
theme::DecorChange XamlTreeBackend::PlaceDecor(theme::NodeId id, theme::PseudoElement slot, const theme::Decor& decor) {
    controls::Panel panel{nullptr};
    if (xaml::DependencyObject object = Resolve(id)) panel = object.try_as<controls::Panel>();
    if (!TakesDecor(panel)) return theme::DecorChange::Refused;
    controls::UIElementCollection children = panel.Children();
    auto key = std::make_pair(id, slot);
    auto known = m_decors.find(key);
    const bool same = known != m_decors.end() && known->second.decor == decor;
    if (same && KeepDecorInPlace(children, known->second.image, slot)) return theme::DecorChange::Unchanged;
    // The same picture with other values (a setting switched: the mascot's size, the bars' width): the element stays,
    // so its transition animates the change, and the bars ease to their new width.
    if (known != m_decors.end() && !same && SameDecorPicture(known->second.decor, decor) &&
        KeepDecorInPlace(children, known->second.image, slot)) {
        std::optional<theme::BarsContent> bars = theme::ReadBarsContent(decor.image);
        if (bars && *bars != theme::ReadBarsContent(known->second.decor.image)) {
            m_bars.SetThick(known->second.picture, bars->thick);
        }
        known->second.decor = decor;
        WriteDecor(known->second, panel);
        BlurDecor(known->second);
        return theme::DecorChange::Applied;
    }
    DecorImage old;  // held until it leaves the panel
    if (known != m_decors.end()) {
        old = known->second;
        ForgetDecor(old.imageId);
    }
    std::optional<DecorImage> made = MakeDecor(panel, slot, decor);
    if (!made) return theme::DecorChange::Refused;
    const DecorImage& held = m_decors[key] = *std::move(made);
    WriteDecor(held, panel);
    std::uint32_t index = 0;
    if (old.image && children.IndexOf(old.image, index)) {
        children.SetAt(index, held.image);
    } else if (slot == theme::PseudoElement::Before) {
        children.InsertAt(0, held.image);
    } else {
        children.Append(held.image);
    }
    m_bars.Drop(old.picture);
    m_fluid.Drop(old.picture);
    // In the tree first: the compositor animates an element that has its visual.
    for (const auto& [property, value] : decor.properties) {
        if (property == "Animation") WriteRaw(held.imageId, property, value);
    }
    BlurDecor(held);
    if (held.mover) m_mover.Attach(held.imageId, held.mover);
    return theme::DecorChange::Applied;
}

// The picture `decor` names, and what stands in the panel for it; nothing when there is no compositor to draw it with.
std::optional<XamlTreeBackend::DecorImage> XamlTreeBackend::MakeDecor(const controls::Panel& panel,
                                                                      theme::PseudoElement slot,
                                                                      const theme::Decor& decor) {
    DecorImage made{winrt::make_weak(panel)};
    made.decor = decor;
    const wchar_t* name = slot == theme::PseudoElement::Before ? L"AmpifyDecorBefore" : L"AmpifyDecorAfter";
    if (std::optional<theme::BarsContent> bars = theme::ReadBarsContent(decor.image)) {
        made.picture = m_bars.Make(*bars, name);
    } else if (decor.image.starts_with(theme::kArtworkImage)) {
        // The song's artwork, painted by a brush FollowArtwork keeps up to date: a Border, so it moves and turns.
        made.picture = ArtworkDecor(decor.image, name);
    } else if (decor.image.starts_with(theme::kImmersionContent)) {
        made.picture = m_immersion.Make(name);
        if (!made.picture) return std::nullopt;
    } else if (decor.image.starts_with(theme::kFluidContent)) {
        made.picture = m_fluid.Make(name, theme::ReadFluidBlur(decor.image), [artwork = m_artworkColours] {
            std::lock_guard<std::mutex> guard(artwork->lock);
            return artwork->fluid;
        });
        if (!made.picture) return std::nullopt;
    } else {
        made.picture = DecorImageFrom(decor.image, slot);
    }
    made.image = made.picture;
    const auto wrap = [&made] {
        controls::Grid around = DecorGrid();
        around.Children().Append(made.image);
        made.image = around;
        return around;
    };
    if (Blurs(decor)) {
        // ElementBlur draws an only child in place of its parent, itself in a parent whose child visual is free. The
        // grid takes the size, opacity and transform, so they apply to the blurred picture.
        made.blurred = controls::Border();
        made.blurred.Child(made.picture);
        made.image = made.blurred;
        wrap();
    }
    if (slot == theme::PseudoElement::Before && decor.image.starts_with(theme::kArtworkImage)) {
        // The script's move has a grid of its own, under the one the theme's transform and animations write to.
        made.mover = wrap();
        wrap();
    }
    if (made.image != made.picture) made.image.Name(name);
    if (decor.image.starts_with(theme::kArtworkImage) && DecorTurns(decor)) KeepSquareOnDiagonal(made.image);
    // Decorative only: a click goes through to what lies under it. Spinning artwork's record over the play bar's
    // artwork took the click that opens Apple's mini player.
    made.image.IsHitTestVisible(false);
    made.imageId = reinterpret_cast<std::uint64_t>(winrt::get_abi(made.image.as<xaml::DependencyObject>()));
    return made;
}

// `filter` goes to the picture alone, once it is in the tree; the transition is that of the layer.
void XamlTreeBackend::BlurDecor(const DecorImage& held) {
    if (!held.blurred) return;
    for (const auto& [property, value] : held.decor.properties) {
        if (property == "Blur" && value.kind == theme::ValueKind::Blur && m_blur.Read(held.imageId) != value.text) {
            m_blur.Write(held.imageId, held.blurred, value.text, FilterTransition(held.imageId));
        }
    }
}

// Size, margin, alignment, cell, opacity, transform: the values AppliesToDecor lets through, written as on any element.
// Over the whole Grid unless the theme names a row or a column, so the image lies over the panel.
void XamlTreeBackend::WriteDecor(const DecorImage& held, const controls::Panel& panel) {
    const theme::NodeId imageId = held.imageId;
    const theme::Decor& decor = held.decor;
    bool row = false;
    bool column = false;
    // The transition first: the transform written after it eases (WriteTransform reads it).
    for (const auto& [property, value] : decor.properties) {
        if (property == "Transition") WriteRaw(imageId, property, value);
    }
    for (const auto& [property, value] : decor.properties) {
        row = row || property == "Grid.Row" || property == "Grid.RowSpan";
        column = column || property == "Grid.Column" || property == "Grid.ColumnSpan";
        // The animation and the blur come once the layer is in the tree (PlaceDecor).
        if (property != "Animation" && property != "Foreground" && property != "Transition" && property != "Blur") {
            WriteRaw(imageId, property, value);
        }
    }
    const xaml::FrameworkElement& element = held.image;
    // `color` paints the bars of bars(n); an image has no colour of its own.
    auto bars = decor.image.starts_with(theme::kBarsContent) ? held.picture.try_as<controls::Grid>() : nullptr;
    for (const auto& [property, value] : decor.properties) {
        if (property != "Foreground" || !bars) continue;
        media::Brush brush{nullptr};
        if (value.kind == theme::ValueKind::Color) {
            if (std::optional<ColorValue> color = ColorFromText(value.text)) brush = media::SolidColorBrush(*color);
        } else if (value.kind == theme::ValueKind::Gradient) {
            brush = GradientFrom(value.text);
        }
        if (brush) m_bars.SetBrush(bars, brush);
    }
    auto grid = panel.try_as<controls::Grid>();
    if (!grid) return;
    auto span = [](std::uint32_t count) { return std::max<std::int32_t>(1, static_cast<std::int32_t>(count)); };
    if (!row) controls::Grid::SetRowSpan(element, span(grid.RowDefinitions().Size()));
    if (!column) controls::Grid::SetColumnSpan(element, span(grid.ColumnDefinitions().Size()));
}

// What a decor was given goes with it: a new element at the same address must not ease a transform it never asked to.
void XamlTreeBackend::ForgetDecor(theme::NodeId imageId) {
    m_animations.Forget(imageId);
    m_tables.Forget(imageId);
    m_blur.Forget(imageId);
    m_mover.Forget(imageId);
}

bool XamlTreeBackend::IsDecorId(theme::NodeId id) const {
    return std::any_of(m_decors.begin(), m_decors.end(),
                       [id](const auto& entry) { return entry.second.imageId == id; });
}

// Out of its panel, or gone with it.
void XamlTreeBackend::LetGoOfDecor(const DecorImage& held) {
    m_bars.Drop(held.picture);
    m_fluid.Drop(held.picture);
    ForgetDecor(held.imageId);
}

theme::DecorChange XamlTreeBackend::RemoveDecor(theme::NodeId id, theme::PseudoElement slot) {
    auto known = m_decors.find(std::make_pair(id, slot));
    if (known == m_decors.end()) return theme::DecorChange::Unchanged;
    DecorImage held = std::move(known->second);  // released at the end of this call, on the interface thread
    m_decors.erase(known);
    LetGoOfDecor(held);
    controls::Panel panel = held.panel.get();
    if (!panel) return theme::DecorChange::Refused;
    controls::UIElementCollection children = panel.Children();
    std::uint32_t index = 0;
    if (children.IndexOf(held.image, index)) children.RemoveAt(index);
    return theme::DecorChange::Applied;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
