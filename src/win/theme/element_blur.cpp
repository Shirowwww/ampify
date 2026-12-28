#include <windows.h>
#include <unknwn.h>
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include "element_blur.hpp"

#include "../artwork/artwork_passthrough.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/theme/blur_band.hpp"
#include "../../core/theme/css_values.hpp"
#include "../artwork/image_effects.hpp"
#include "../lyrics/lyrics_overlay.hpp"
#include "../../core/ui/apple_names.hpp"

namespace ampify::win {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace media = winrt::Microsoft::UI::Xaml::Media;
namespace comp = winrt::Microsoft::UI::Composition;
using winrt::Windows::Foundation::IInspectable;

namespace {

constexpr wchar_t kSource[] = L"source";
constexpr wchar_t kOpacity[] = L"Opacity";
constexpr size_t kMaxFactories = 64;  // a theme uses a handful of colour filters; past this, the cache starts again
constexpr size_t kAmountOnly = 1;
constexpr size_t kWithEdges = 3;
constexpr size_t kWithColours = 23;

// Apple's footers under the lines of a scroller (the writers of the lyrics, at the end of their column). A filter on
// the scroller never blurs them, wherever its edges fall: they are read, not sung, and blurred they cannot be.
constexpr const wchar_t* kSharpFooters[] = {apple_ui::wide::kLyricsFooter};
constexpr float kNoFooter = 1.0e7f;  // the footer's top while none is laid out: below any content
// Where the content stops blurring, in the copies' space: at the footer's top as scrolled (and moved by the element's
// Translation, as the content inside the copies is), never above the element's own sharp middle.
constexpr wchar_t kCut[] = L"Max(place.Band, place.Footer + scroll.Translation.Y + own.Translation.Y)";

// The gradient that shows the blurred copy at the top and bottom (opaque there) and the sharp one in the middle (its
// inverse). A side of 0 starts clear.
comp::CompositionLinearGradientBrush EdgeMask(const comp::Compositor& compositor, BlurEdges edges, bool inverse) {
    comp::CompositionLinearGradientBrush mask = compositor.CreateLinearGradientBrush();
    mask.StartPoint({0, 0});
    mask.EndPoint({0, 1});
    const winrt::Windows::UI::Color blur{255, 0, 0, 0};
    const winrt::Windows::UI::Color sharp{0, 0, 0, 0};
    auto at = [&](bool blurred) { return (blurred != inverse) ? blur : sharp; };
    for (auto [offset, colour] : {std::pair{0.0f, at(edges.top > 0)}, std::pair{edges.top, at(false)},
                                  std::pair{1.0f - edges.bottom, at(false)}, std::pair{1.0f, at(edges.bottom > 0)}}) {
        mask.ColorStops().Append(compositor.CreateColorGradientStop(offset, colour));
    }
    return mask;
}

// The sharp copy's mask when the element itself shows in the middle (ClipAway): the copy only in the bands where it
// fades into the blurred one, clear in the middle, so the element's own drawing shows there. A copy of Apple's
// word-by-word lyrics lost the lighting of all but a line's last row.
comp::CompositionLinearGradientBrush EdgeBandMask(const comp::Compositor& compositor, BlurEdges edges) {
    comp::CompositionLinearGradientBrush mask = compositor.CreateLinearGradientBrush();
    mask.StartPoint({0, 0});
    mask.EndPoint({0, 1});
    const winrt::Windows::UI::Color shown{255, 0, 0, 0};
    const winrt::Windows::UI::Color clear{0, 0, 0, 0};
    const float top = edges.top;
    const float bottom = 1.0f - edges.bottom;
    for (auto [offset, colour] : {std::pair{0.0f, edges.top > 0 ? clear : shown}, std::pair{top, shown},
                                  std::pair{top, clear}, std::pair{bottom, clear},  // hard edges: the element's own
                                  std::pair{bottom, shown}, std::pair{1.0f, edges.bottom > 0 ? clear : shown}}) {
        mask.ColorStops().Append(compositor.CreateColorGradientStop(offset, colour));
    }
    return mask;
}

// The element itself shows in its sharp middle when the filter only blurs the edges: the copies are needed only where
// it is blurred (and a colour filter must cover all of it).
bool ShowsOwnMiddle(const ImageFilter& filter) {
    return filter.amount > 0 && !(filter.edges == BlurEdges{}) && !filter.colours;
}

float ScreenScale(const xaml::UIElement& element) {
    const xaml::XamlRoot root = element ? element.XamlRoot() : nullptr;
    return root ? static_cast<float>(root.RasterizationScale()) : 1.0f;
}

comp::CompositionMaskBrush Masked(const comp::Compositor& compositor, const comp::CompositionBrush& source,
                                  const comp::CompositionBrush& mask) {
    comp::CompositionMaskBrush masked = compositor.CreateMaskBrush();
    masked.Source(source);
    masked.Mask(mask);
    return masked;
}

bool ShowsNothing(const ImageFilter& filter) {
    return filter.amount <= 0 && !filter.colours;
}

std::string ColoursKey(const ImageFilter& filter) {
    return filter.colours ? theme::FormatMatrix(*filter.colours) : std::string();
}

// An empty grid of Ampify's in `element`'s cell of `parent`, just above it and letting the pointer through: its child
// visual is free when the parent's is taken. Nothing when the parent is no panel.
xaml::Controls::Grid HostBeside(const xaml::FrameworkElement& element, const xaml::UIElement& parent) {
    auto panel = parent.try_as<xaml::Controls::Panel>();
    uint32_t index = 0;
    if (!panel || !panel.Children().IndexOf(element, index)) return nullptr;
    xaml::Controls::Grid host;
    host.Name(winrt::to_hstring(kEffectHostName));
    host.IsHitTestVisible(false);
    host.Width(element.ActualWidth());
    host.Height(element.ActualHeight());
    host.HorizontalAlignment(element.HorizontalAlignment());
    host.VerticalAlignment(element.VerticalAlignment());
    host.Margin(element.Margin());  // the same place in the cell as the element
    xaml::Controls::Grid::SetRow(host, xaml::Controls::Grid::GetRow(element));
    xaml::Controls::Grid::SetColumn(host, xaml::Controls::Grid::GetColumn(element));
    xaml::Controls::Grid::SetRowSpan(host, xaml::Controls::Grid::GetRowSpan(element));
    xaml::Controls::Grid::SetColumnSpan(host, xaml::Controls::Grid::GetColumnSpan(element));
    xaml::Controls::Canvas::SetZIndex(host, xaml::Controls::Canvas::GetZIndex(element));
    panel.Children().InsertAt(index + 1, host);
    return host;
}

// Where `content` is laid out in `host`, from the layout offsets alone (no transform, no Translation): `host` is the
// parent, or Ampify's grid in that parent. Nothing when `content` is not under the parent.
std::optional<winrt::Windows::Foundation::Point> LayoutOrigin(const xaml::UIElement& content, const xaml::UIElement& host,
                                                              const xaml::UIElement& parent) {
    constexpr int kMaxDepth = 16;
    if (!parent) return std::nullopt;
    float x = 0;
    float y = 0;
    xaml::DependencyObject at = content;
    for (int depth = 0; at && at != parent; depth++) {
        if (depth == kMaxDepth) return std::nullopt;
        if (auto node = at.try_as<xaml::UIElement>()) {
            x += node.ActualOffset().x;
            y += node.ActualOffset().y;
        }
        at = media::VisualTreeHelper::GetParent(at);
    }
    if (!at) return std::nullopt;
    if (host != parent) {
        x -= host.ActualOffset().x;
        y -= host.ActualOffset().y;
    }
    return winrt::Windows::Foundation::Point{x, y};
}

// A footer of kSharpFooters under `root`, a few levels down: it sits beside the lines, never among them.
xaml::UIElement FindFooter(const xaml::DependencyObject& root) {
    constexpr int kMaxDepth = 6;
    std::vector<std::pair<xaml::DependencyObject, int>> todo{{root, 0}};
    for (size_t i = 0; i < todo.size(); i++) {
        const auto [node, depth] = todo[i];
        if (auto element = node.try_as<xaml::FrameworkElement>()) {
            for (const wchar_t* name : kSharpFooters) {
                if (element.Name() == name) return element;
            }
        }
        if (depth == kMaxDepth || node.try_as<xaml::Controls::ItemsControl>()) continue;
        const int count = media::VisualTreeHelper::GetChildrenCount(node);
        for (int child = 0; child < count; child++) todo.emplace_back(media::VisualTreeHelper::GetChild(node, child), depth + 1);
    }
    return nullptr;
}

}  // namespace

std::optional<ImageFilter> ImageFilter::Parse(const std::string& text) {
    std::vector<double> numbers;
    for (std::string_view piece : theme::SplitArguments(text)) {
        char* end = nullptr;
        const std::string copy(piece);
        numbers.push_back(std::strtod(copy.c_str(), &end));
        if (copy.empty() || *end != '\0') return std::nullopt;
    }
    if (numbers.size() != kAmountOnly && numbers.size() != kWithEdges && numbers.size() != kWithColours) {
        return std::nullopt;
    }
    ImageFilter filter;
    filter.amount = static_cast<float>(numbers[0]);
    if (numbers.size() >= kWithEdges) filter.edges = {static_cast<float>(numbers[1]), static_cast<float>(numbers[2])};
    if (numbers.size() == kWithColours) {
        theme::ColorMatrix matrix{};
        for (size_t i = 0; i < matrix.size(); i++) matrix[i] = static_cast<float>(numbers[kWithEdges + i]);
        if (!theme::IsIdentity(matrix)) filter.colours = matrix;
    }
    return filter;
}

ElementBlur::~ElementBlur() {
    for (auto& item : m_entries) Drop(item.second);
}

bool ElementBlur::Write(theme::NodeId id, const xaml::UIElement& element, const std::string& text, double ms) noexcept {
    try {
        std::optional<ImageFilter> filter = ImageFilter::Parse(text);
        auto framework = element.try_as<xaml::FrameworkElement>();
        if (!filter || !framework) return false;
        auto found = m_entries.find(id);
        // The copies belong to the element's place in the tree: moved elsewhere, it starts again from there.
        auto parent = media::VisualTreeHelper::GetParent(framework).try_as<xaml::UIElement>();
        if (found != m_entries.end() &&
            (found->second.element.get() != framework || found->second.parent.get() != parent)) {
            Drop(found->second);
            m_entries.erase(found);
            found = m_entries.end();
        }
        m_pending.erase(id);  // the newest write wins
        Entry* entry = found != m_entries.end() ? &found->second : nullptr;
        if (!entry) {
            if (ShowsNothing(*filter)) return true;  // nothing filtered, nothing to undo
            // An element just met, or a theme just applied, shows its filter at once. One filtered before (the end of
            // a hover, a new picture) fades it in over the element, cut away once it has.
            const bool fades = ms > 0 && m_seen.count(id) > 0;
            entry = Start(id, framework, !fades);
            if (!entry) {
                if (!ClipAndContentOf(framework)) {
                    Retry(id, framework, text, ms);
                    return true;
                }
                return false;
            }
            if (!fades) ms = 0;
        }
        entry->text = text;
        Animate(id, *entry, *filter, ms);
        return true;
    } catch (const winrt::hresult_error& error) {
        NoteArtworkFilter(std::to_string(id % 100000) + " refused: " + winrt::to_string(error.message()));
        return false;
    } catch (...) {
        return false;
    }
}

std::string ElementBlur::Read(theme::NodeId id) const {
    if (auto pending = m_pending.find(id); pending != m_pending.end()) return pending->second.text;
    auto found = m_entries.find(id);
    return found == m_entries.end() ? "0" : found->second.text;
}

void ElementBlur::Retry(theme::NodeId id, const xaml::FrameworkElement& element, const std::string& text, double ms) {
    Pending& pending = m_pending[id];
    pending.element = winrt::make_weak(element.as<xaml::UIElement>());
    pending.text = text;
    pending.ms = ms;
    std::string children;
    const int count = media::VisualTreeHelper::GetChildrenCount(element);
    for (int i = 0; i < count && i < 4; i++) {
        auto child = media::VisualTreeHelper::GetChild(element, i).try_as<xaml::FrameworkElement>();
        std::string type = child ? winrt::to_string(winrt::get_class_name(child)) : std::string("?");
        children += " " + type.substr(type.rfind('.') + 1) + (child && !child.Name().empty()
                                                                   ? "#" + winrt::to_string(child.Name()) : "");
    }
    std::string type = winrt::to_string(winrt::get_class_name(element));
    NoteArtworkFilter(std::to_string(id % 100000) + " " + type.substr(type.rfind('.') + 1) + "#" +
                      winrt::to_string(element.Name()) + " waits for its picture to settle, " +
                      std::to_string(count) + " child(ren):" + children);
    std::weak_ptr<bool> alive = m_alive;
    pending.laidOut = element.LayoutUpdated(winrt::auto_revoke, [this, alive, id](const IInspectable&,
                                                                                  const IInspectable&) {
        if (alive.expired()) return;
        try {
            auto found = m_pending.find(id);
            if (found == m_pending.end()) return;
            xaml::UIElement target = found->second.element.get();
            auto framework = target.try_as<xaml::FrameworkElement>();
            if (!framework || !ClipAndContentOf(framework)) return;  // still swapping: the next layout
            const std::string text = found->second.text;
            const double ms = found->second.ms;
            m_pending.erase(found);  // revokes this handler, which runs to its end
            NoteArtworkFilter(std::to_string(id % 100000) + " tried again");
            const bool written = Write(id, target, text, ms);
            if (!written) NoteArtworkFilter(std::to_string(id % 100000) + " refused after waiting");
        } catch (...) {
            // Out of the tree for a moment: Sweep drops it.
        }
    });
}

// The element is cut away on screen, all of it, or all but its sharp middle (ShowsOwnMiddle). Set again only when that
// band moves: Place calls it at each layout.
void ElementBlur::ClipAway(Entry& entry) {
    entry.clipPending = false;
    auto clipped = entry.clipped.get();
    if (!clipped) return;
    winrt::Windows::Foundation::Rect band{0, 0, 0, 0};  // nothing of the element shows
    auto sized = clipped.try_as<xaml::FrameworkElement>();
    if (sized && ShowsOwnMiddle(entry.filter)) {
        const float width = static_cast<float>(sized.ActualWidth());
        const float height = static_cast<float>(sized.ActualHeight());
        const auto [top, bottom] = theme::SharpBandOf(height, entry.filter.edges.top, entry.filter.edges.bottom,
                                                      ScreenScale(clipped));
        band = {0, top, width, bottom - top};
    }
    if (entry.scroll) entry.place.InsertScalar(L"Band", band.Y + band.Height);
    if (band == entry.kept) return;
    entry.kept = band;
    if (entry.xamlClip) {
        media::RectangleGeometry shape;
        shape.Rect(band);
        clipped.Clip(shape);
        return;
    }
    comp::Visual own = xaml::Hosting::ElementCompositionPreview::GetElementVisual(clipped);
    if (band.Height <= 0) {
        // A clip of no size cuts nothing: one pixel outside the element cuts it all.
        own.Clip(own.Compositor().CreateRectangleClip(-2, -2, -1, -1));
        return;
    }
    // The clip is in the element's own space, which its Translation moves: taken back by it, the sharp middle stays
    // where the copies' masks leave room for it.
    comp::Compositor compositor = own.Compositor();
    comp::RectangleClip clip = compositor.CreateRectangleClip(band.X, band.Y, band.X + band.Width, band.Y + band.Height);
    if (entry.place) {
        for (auto [side, edge] : {std::pair{L"Top", band.Y}, std::pair{L"Bottom", band.Y + band.Height}}) {
            comp::ExpressionAnimation back = compositor.CreateExpressionAnimation(L"edge - own.Translation.Y");
            back.SetScalarParameter(L"edge", edge);
            back.SetReferenceParameter(L"own", own);
            clip.StartAnimation(side, back);
        }
    }
    own.Clip(clip);
}

void ElementBlur::Forget(theme::NodeId id) noexcept {
    m_pending.erase(id);
    m_seen.erase(id);
    auto found = m_entries.find(id);
    if (found == m_entries.end()) return;
    Drop(found->second);
    m_entries.erase(found);
}

void ElementBlur::Sweep() noexcept {
    std::erase_if(m_pending, [](const auto& item) { return !item.second.element.get(); });
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it->second.element.get() && it->second.content.get() && it->second.parent.get() && it->second.host.get()) {
            ++it;
            continue;
        }
        NoteArtworkFilter(std::to_string(it->first % 100000) + " dropped, its element gone");
        Drop(it->second);
        it = m_entries.erase(it);
    }
}

// The element Ampify clips away on screen and the one it draws into the surface: the element and its only child. An
// element Apple animates through its facade properties (Scale, Translation: the play bar's artwork) refuses its own
// visual; then its only child is clipped, and that child's picture (its Image, or else its first child) is drawn.
std::optional<ElementBlur::ClipAndContent> ElementBlur::ClipAndContentOf(const xaml::FrameworkElement& element) {
    if (media::VisualTreeHelper::GetChildrenCount(element) != 1) return std::nullopt;
    auto child = media::VisualTreeHelper::GetChild(element, 0).try_as<xaml::FrameworkElement>();
    if (!child) return std::nullopt;
    try {
        return ClipAndContent{element, child, xaml::Hosting::ElementCompositionPreview::GetElementVisual(element)};
    } catch (...) {
        // The element uses its facade properties: one level down.
    }
    const int count = media::VisualTreeHelper::GetChildrenCount(child);
    if (count == 0) return std::nullopt;
    xaml::UIElement picture{nullptr};
    for (int i = 0; i < count && !picture; i++) {
        picture = media::VisualTreeHelper::GetChild(child, i).try_as<xaml::Controls::Image>();
    }
    if (!picture) picture = media::VisualTreeHelper::GetChild(child, 0).try_as<xaml::UIElement>();
    if (!picture) return std::nullopt;
    try {
        return ClipAndContent{child, picture, xaml::Hosting::ElementCompositionPreview::GetElementVisual(child)};
    } catch (...) {
        // The child used its facade properties too (a theme's zoom on it, for the rest of the session): it is cut
        // away by its XAML clip, and the picture, whose own visual is still free, is drawn.
    }
    try {
        xaml::Hosting::ElementCompositionPreview::GetElementVisual(picture);
        return ClipAndContent{child, picture, nullptr, true};
    } catch (...) {
        return std::nullopt;
    }
}

// The copies live in the parent's child visual, at the content's place: a child visual of the element itself would
// be cut away with it. The content's own visual is drawn into the surface, which the element's clip does not reach.
ElementBlur::Entry* ElementBlur::Start(theme::NodeId id, const xaml::FrameworkElement& element, bool clip) {
    std::optional<ClipAndContent> pair = ClipAndContentOf(element);
    auto parent = media::VisualTreeHelper::GetParent(element).try_as<xaml::UIElement>();
    if (!pair || !parent) {
        NoteArtworkFilter(std::string(pair ? "no parent" : "no single child with a visual"));
        return nullptr;
    }
    const xaml::UIElement content = pair->content;
    // Apple's own child visual (or another of Ampify's) would be replaced and lost: the copies go beside the element.
    xaml::UIElement host = parent;
    const bool ownHost = static_cast<bool>(xaml::Hosting::ElementCompositionPreview::GetElementChildVisual(parent));
    if (ownHost) {
        host = HostBeside(element, parent);
        if (!host) {
            NoteArtworkFilter("no room beside the element for the copies");
            return nullptr;
        }
    }

    comp::Visual own = pair->visual;
    comp::Compositor compositor =
        (own ? own : xaml::Hosting::ElementCompositionPreview::GetElementVisual(content)).Compositor();
    if (m_compositor != compositor) {
        m_factories.clear();
        m_compositor = compositor;
    }
    Entry entry;
    entry.element = HeldElement(element);
    entry.clipped = HeldElement(pair->clipped);
    entry.parent = HeldElement(parent);
    entry.host = HeldElement(host);
    entry.ownHost = ownHost;
    entry.lyrics = HoldsLyricsLines(parent);
    entry.content = HeldElement(content);
    entry.surface = compositor.CreateVisualSurface();
    entry.surface.SourceVisual(xaml::Hosting::ElementCompositionPreview::GetElementVisual(content));
    entry.copy = compositor.CreateSurfaceBrush(entry.surface);
    entry.copy.Stretch(comp::CompositionStretch::None);
    entry.copy.HorizontalAlignmentRatio(0);
    entry.copy.VerticalAlignmentRatio(0);
    entry.layer = compositor.CreateContainerVisual();

    entry.xamlClip = pair->xamlClip;
    if (entry.xamlClip) {
        entry.xamlClipBefore = pair->clipped.Clip();
    } else {
        entry.clipBefore = own.Clip();
        xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(pair->clipped, true);
        entry.place = compositor.CreatePropertySet();
        entry.place.InsertVector3(L"Offset", {0, 0, 0});
        // The layer and its masks stay where the element is laid out; the content inside moves with the element. Moving
        // the whole layer took the blurred edges along: shifted down to centre the sung line, the top edge blurred it.
        comp::ExpressionAnimation follow = compositor.CreateExpressionAnimation(L"place.Offset");
        follow.SetReferenceParameter(L"place", entry.place);
        entry.layer.StartAnimation(L"Offset", follow);
        comp::ExpressionAnimation inside =
            compositor.CreateExpressionAnimation(L"Vector2(-clipped.Translation.X, -clipped.Translation.Y)");
        inside.SetReferenceParameter(L"clipped", own);
        entry.surface.StartAnimation(L"SourceOffset", inside);
        if (auto scroller = element.try_as<xaml::Controls::ScrollViewer>()) {
            entry.scroll = xaml::Hosting::ElementCompositionPreview::GetScrollViewerManipulationPropertySet(scroller);
            entry.place.InsertScalar(L"Footer", kNoFooter);
            entry.place.InsertScalar(L"Band", 0);
        }
    }
    xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host, entry.layer);
    Entry& kept = m_entries.insert_or_assign(id, std::move(entry)).first->second;
    m_seen.insert(id);
    if (clip) ClipAway(kept);
    else kept.clipPending = true;
    Place(kept);
    std::weak_ptr<bool> alive = m_alive;
    kept.laidOut = element.LayoutUpdated([this, alive, id](const IInspectable&, const IInspectable&) {
        if (alive.expired()) return;
        try {
            if (auto found = m_entries.find(id); found != m_entries.end()) Place(found->second);
        } catch (...) {
            // Out of the parent's tree for a moment: the next pass places it, or Sweep drops it.
        }
    });
    return &kept;
}

comp::CompositionEffectFactory ElementBlur::Factory(const std::string& key, const ImageFilter& filter, bool blurs) {
    if (auto found = m_factories.find(key); found != m_factories.end()) return found->second;
    if (m_factories.size() >= kMaxFactories) m_factories.clear();
    effects::Source source = comp::CompositionEffectSourceParameter(kSource);
    if (filter.colours) source = effects::ColorMatrixOf(source, *filter.colours).as<effects::Source>();
    comp::CompositionEffectFactory factory =
        blurs ? m_compositor.CreateEffectFactory(effects::GaussianBlur(source), {effects::kBlurAmount})
              : m_compositor.CreateEffectFactory(source.as<effects::Effect>());
    m_factories.emplace(key, factory);
    return factory;
}

// The content in the filter's colours, sharp, and blurred when `blurs`: without colours, the sharp copy is the surface
// itself, which costs no pass.
ElementBlur::Look ElementBlur::MakeLook(Entry& entry, const ImageFilter& filter, bool blurs) {
    Look look;
    look.colours = ColoursKey(filter);
    look.blurs = blurs;
    comp::Compositor compositor = entry.layer.Compositor();
    if (filter.colours) {
        comp::CompositionEffectBrush tinted = Factory("sharp" + look.colours, filter, false).CreateBrush();
        tinted.SetSourceParameter(kSource, entry.copy);
        look.sharpBrush = tinted;
    } else {
        look.sharpBrush = entry.copy;
    }
    if (blurs) {
        look.blurBrush = Factory("blur" + look.colours, filter, true).CreateBrush();
        look.blurBrush.SetSourceParameter(kSource, entry.copy);
    }
    look.visual = compositor.CreateContainerVisual();
    look.sharp = compositor.CreateSpriteVisual();
    look.blurred = compositor.CreateSpriteVisual();
    look.visual.Children().InsertAtTop(look.sharp);
    look.visual.Children().InsertAtTop(look.blurred);
    CutAtFooter(entry, look);
    return look;
}

// In a scroller with a footer, the look's copies stop at the footer's top, and the content as it is shows from there
// down: no blur reaches the footer, and the lines' blur does not run into it.
void ElementBlur::CutAtFooter(const Entry& entry, Look& look) {
    auto clipped = entry.clipped.get();
    if (!entry.scroll || !clipped) return;
    comp::Compositor compositor = look.visual.Compositor();
    const comp::Visual own = xaml::Hosting::ElementCompositionPreview::GetElementVisual(clipped);
    look.below = compositor.CreateSpriteVisual();
    look.below.Brush(look.sharpBrush);
    look.visual.Children().InsertAtTop(look.below);
    const std::wstring cut = kCut;
    for (auto [sprite, side, text] : {std::tuple{look.sharp, L"BottomInset", L"Max(0, sprite.Size.Y - " + cut + L")"},
                                      std::tuple{look.blurred, L"BottomInset", L"Max(0, sprite.Size.Y - " + cut + L")"},
                                      std::tuple{look.below, L"TopInset", L"Max(0, " + cut + L")"}}) {
        comp::InsetClip clip = compositor.CreateInsetClip();
        comp::ExpressionAnimation inset = compositor.CreateExpressionAnimation(text);
        inset.SetReferenceParameter(L"place", entry.place);
        inset.SetReferenceParameter(L"scroll", entry.scroll);
        inset.SetReferenceParameter(L"own", own);
        inset.SetReferenceParameter(L"sprite", sprite);
        clip.StartAnimation(side, inset);
        sprite.Clip(clip);
    }
}

// The footer's top in the scrolled content, from layout: Apple lays it out once the lyrics are in.
void ElementBlur::FollowFooter(Entry& entry) {
    auto element = entry.element.get();
    if (!entry.scroll || !element) return;
    xaml::UIElement footer = entry.footer.get();
    if (!footer) {
        footer = FindFooter(element);
        if (footer) entry.footer = winrt::make_weak(footer);
    }
    std::optional<winrt::Windows::Foundation::Point> origin =
        footer ? LayoutOrigin(footer, element, element) : std::nullopt;
    const float top = origin ? origin->Y : kNoFooter;
    float before = 0;
    if (entry.place.TryGetScalar(L"Footer", before) == comp::CompositionGetValueStatus::Succeeded && before == top) return;
    entry.place.InsertScalar(L"Footer", top);
}

// Puts `look` on top, blurred by `blur` for a start.
void ElementBlur::AddLook(Entry& entry, Look look, float blur) {
    if (look.blurBrush) look.blurBrush.Properties().InsertScalar(effects::kBlurAmount, blur);
    entry.layer.Children().InsertAtTop(look.visual);
    entry.looks.push_back(std::move(look));
    Shape(entry, entry.looks.back(), entry.filter.edges);
    Place(entry);
}

// The copies follow the content's place in the parent and its size; Apple moves the lines inside it, not it.
void ElementBlur::Place(Entry& entry) {
    auto content = entry.content.get().try_as<xaml::FrameworkElement>();
    auto host = entry.host.get();
    if (!content || !host) return;
    if (entry.lyrics) ShowOwnLines(entry.parent.get(), OwnLines::Filter, true);
    if (auto grid = host.try_as<xaml::FrameworkElement>(); entry.ownHost && grid) {
        if (auto element = entry.element.get()) {
            if (grid.Width() != element.ActualWidth()) grid.Width(element.ActualWidth());
            if (grid.Height() != element.ActualHeight()) grid.Height(element.ActualHeight());
        }
    }
    // The expression adds the clipped element's Translation, so the place leaves it out. TransformToVisual counted it
    // some times and not others (a Translation set on the compositor reaches XAML late): the copies then stood a
    // shift away from the element's sharp middle, a line cut at the top and doubled at the bottom. The layout's own
    // offsets never count it.
    std::optional<winrt::Windows::Foundation::Point> laid = entry.place ? LayoutOrigin(content, host, entry.parent.get())
                                                                        : std::nullopt;
    winrt::Windows::Foundation::Point origin = laid ? *laid : content.TransformToVisual(host).TransformPoint({0, 0});
    const winrt::Windows::Foundation::Numerics::float2 size{static_cast<float>(content.ActualWidth()),
                                                             static_cast<float>(content.ActualHeight())};
    if (entry.place) {
        entry.place.InsertVector3(L"Offset", {origin.X, origin.Y, 0});
    } else if (entry.layer.Offset().x != origin.X || entry.layer.Offset().y != origin.Y) {
        entry.layer.Offset({origin.X, origin.Y, 0});
    }
    if (entry.surface.SourceSize() != size) entry.surface.SourceSize(size);
    const float scale = ScreenScale(content);
    for (Look& look : entry.looks) {
        if (look.sharp.Size() == size && look.scale == scale) continue;
        look.scale = scale;
        look.sharp.Size(size);
        look.blurred.Size(size);
        if (look.below) look.below.Size(size);
        Shape(entry, look, entry.filter.edges);  // the masks meet the element's clip on a whole pixel of this size
    }
    FollowFooter(entry);
    if (!entry.clipPending) ClipAway(entry);  // the element's sharp middle follows its size
}

// Unblurred, the sharp copy shows alone. Blurred without edges, the blurred one alone. With edges, the blurred one
// towards the top and bottom, the element itself in the middle, and the sharp copy where they meet (in the middle too
// under a colour filter), the masks adding up to the whole content.
void ElementBlur::Shape(Entry& entry, Look& look, BlurEdges edges) {
    comp::Compositor compositor = entry.layer.Compositor();
    if (!look.blurs) {
        look.blurred.IsVisible(false);
        look.sharp.IsVisible(true);
        look.sharp.Brush(look.sharpBrush);
        return;
    }
    look.blurred.IsVisible(true);
    if (edges == BlurEdges{}) {
        look.sharp.IsVisible(false);
        look.blurred.Brush(look.blurBrush);
        return;
    }
    if (const float height = look.sharp.Size().y; height > 0) {
        const auto [top, bottom] = theme::SharpBandOf(height, edges.top, edges.bottom, look.scale);
        edges = {top / height, 1.0f - bottom / height};
    }
    look.sharp.IsVisible(true);
    const bool ownMiddle = look.colours.empty();  // as ShowsOwnMiddle: a colour filter covers the whole element
    look.sharp.Brush(Masked(compositor, look.sharpBrush,
                            ownMiddle ? EdgeBandMask(compositor, edges) : EdgeMask(compositor, edges, true)));
    look.blurred.Brush(Masked(compositor, look.blurBrush, EdgeMask(compositor, edges, false)));
}

// Same colours: the blur eases on the look that shows (a look that did not blur gives way at once to one that blurs
// from 0, which looks the same). New colours: a new look fades in over the old ones, their blurs easing together.
void ElementBlur::Animate(theme::NodeId id, Entry& entry, const ImageFilter& filter, double ms) {
    const ImageFilter before = entry.filter;
    const std::uint64_t generation = entry.generation = ++m_writes;
    entry.filter = filter;
    const bool fadesIn = entry.looks.empty() && entry.clipPending && ms > 0;
    if (!fadesIn && (ms <= 0 || entry.looks.empty())) {
        for (Look& look : entry.looks) entry.layer.Children().Remove(look.visual);
        entry.looks.clear();
        if (!ShowsNothing(filter)) AddLook(entry, MakeLook(entry, filter, filter.amount > 0), filter.amount);
        Settle(id, entry);
        return;
    }
    comp::Compositor compositor = entry.layer.Compositor();
    comp::CompositionScopedBatch batch = compositor.CreateScopedBatch(comp::CompositionBatchTypes::Animation);
    const bool blurs = filter.amount > 0 || before.amount > 0;
    if (fadesIn || entry.looks.back().colours != ColoursKey(filter)) {
        AddLook(entry, MakeLook(entry, filter, blurs), before.amount);
        comp::ScalarKeyFrameAnimation fade = compositor.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0.0f, 0.0f);
        fade.InsertKeyFrame(1.0f, 1.0f, effects::EaseOut(compositor));
        fade.Duration(effects::Milliseconds(ms));
        entry.looks.back().visual.StartAnimation(kOpacity, fade);
    } else if (!entry.looks.back().blurs && blurs) {
        entry.layer.Children().Remove(entry.looks.back().visual);
        entry.looks.pop_back();
        AddLook(entry, MakeLook(entry, filter, true), before.amount);
    } else if (!(before.edges == filter.edges)) {
        Shape(entry, entry.looks.back(), filter.edges);
    }
    comp::ScalarKeyFrameAnimation easing = compositor.CreateScalarKeyFrameAnimation();
    easing.InsertKeyFrame(1.0f, filter.amount, effects::EaseOut(compositor));
    easing.Duration(effects::Milliseconds(ms));
    for (Look& look : entry.looks) {
        if (!look.blurBrush) continue;
        look.blurBrush.StopAnimation(effects::kBlurAmount);  // the blur stays where it was, and eases on from there
        look.blurBrush.StartAnimation(effects::kBlurAmount, easing);
    }
    batch.End();
    std::weak_ptr<bool> alive = m_alive;
    batch.Completed([this, alive, id, generation](const IInspectable&, const comp::CompositionBatchCompletedEventArgs&) {
        if (alive.expired()) return;
        auto found = m_entries.find(id);
        if (found == m_entries.end() || found->second.generation != generation) return;
        try {
            Settle(id, found->second);
        } catch (...) {
            // Torn down meanwhile: Sweep drops it.
        }
    });
}

// Once the easing is over, only the last look stays; an unblurred one stops paying for its blur, and a filter of
// nothing gives the element back.
void ElementBlur::Settle(theme::NodeId id, Entry& entry) {
    if (ShowsNothing(entry.filter)) {
        NoteArtworkFilter(std::to_string(id % 100000) + " given back");
        Drop(entry);
        m_entries.erase(id);
        return;
    }
    ClipAway(entry);  // the copies cover the element now, or the filter's edges moved
    while (entry.looks.size() > 1) {
        entry.layer.Children().Remove(entry.looks.front().visual);
        entry.looks.erase(entry.looks.begin());
    }
    if (entry.looks.back().blurs && entry.filter.amount <= 0) {
        entry.layer.Children().Remove(entry.looks.back().visual);
        entry.looks.pop_back();
        AddLook(entry, MakeLook(entry, entry.filter, false), 0);
    }
}

// Each step on its own: one that fails (an element already torn down) leaves the others to run.
void ElementBlur::Drop(Entry& entry) noexcept {
    try {
        if (auto element = entry.element.get()) element.LayoutUpdated(entry.laidOut);
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    try {
        if (entry.lyrics) ShowOwnLines(entry.parent.get(), OwnLines::Filter, false);
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    try {
        if (auto clipped = entry.clipped.get(); clipped && entry.xamlClip) {
            clipped.Clip(entry.xamlClipBefore);
        } else if (clipped) {
            xaml::Hosting::ElementCompositionPreview::GetElementVisual(clipped).Clip(entry.clipBefore);
        }
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    try {
        auto host = entry.host.get();
        if (host && xaml::Hosting::ElementCompositionPreview::GetElementChildVisual(host) == entry.layer) {
            xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host, nullptr);
        }
        auto panel = entry.parent.get().try_as<xaml::Controls::Panel>();
        uint32_t index = 0;
        if (entry.ownHost && host && panel && panel.Children().IndexOf(host, index)) panel.Children().RemoveAt(index);
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
    try {
        if (entry.surface) entry.surface.SourceVisual(nullptr);
    } catch (...) {
        // The element may be torn down already: nothing is left to put back.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
