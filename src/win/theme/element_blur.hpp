#pragma once
// `filter`: XAML has no filters. The element's content is drawn into a surface of its own (Composition's visual
// surface), filtered there (Direct2D's colour matrix, then its Gaussian blur: image_effects.*), and shown in the
// element's place, the element itself being clipped away on screen; pointer input still goes to the element. With
// edges, a mask shows the blurred copy towards the top and bottom, and the element itself is left in the sharp middle
// (a copy loses what Apple draws on its own layers: the lighting of word-by-word lyrics). A blur of the
// backdrop instead fed back on itself over Apple's own blurred full-screen background. A transition of `filter` eases
// the blur on the compositor's thread and crossfades a change of colours (Composition animates no colour matrix).

#if defined(AMPIFY_WITH_XAML)

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/theme/color_matrix.hpp"
#include "../../core/theme/element_table.hpp"
#include "../xaml/xaml_chrome.hpp"

namespace ampify::win {

// The name of the grid that holds the copies beside an element whose parent's child visual is taken: the theme
// engine's walk leaves it out, so that no selector meets it.
inline constexpr char kEffectHostName[] = "AmpifyEffectHost";

// The shares of the height blurred at the top and at the bottom (0 to 0.5); both 0: the whole rectangle.
struct BlurEdges {
    float top = 0;
    float bottom = 0;
    bool operator==(const BlurEdges&) const = default;
};

// What ValueKind::Blur says: the blur, its edges, and the colour matrix (none: the colours as they are).
struct ImageFilter {
    float amount = 0;
    BlurEdges edges;
    std::optional<theme::ColorMatrix> colours;

    // From the text of a ValueKind::Blur value; nothing when it does not read.
    static std::optional<ImageFilter> Parse(const std::string& text);
};

class ElementBlur {
public:
    explicit ElementBlur(theme::ElementTables& tables);
    ElementBlur(const ElementBlur&) = delete;
    ElementBlur& operator=(const ElementBlur&) = delete;
    ~ElementBlur() { m_entries.DropAll(); }

    // Filters `element` as `text` (a ValueKind::Blur value) says, easing for `ms` from what it shows now (0: at
    // once); "0" shows the element as before. When the parent already holds a child visual (Apple's, around the play
    // bar's artwork), the copies go in an empty grid of Ampify's laid in the element's cell, just above it. False when
    // the text does not read, the element does not hold exactly one child, or the parent holds a child visual and is
    // no panel. Interface thread only.
    bool Write(theme::NodeId id, const winrt::Microsoft::UI::Xaml::UIElement& element, const std::string& text,
               double ms) noexcept;

    // What was last written for `id`: "0" when none.
    std::string Read(theme::NodeId id) const;

    // Gives back and forgets the element of `id`: one Ampify made (a ::before or ::after layer) is held strongly, so
    // the sweep never sees it go. Interface thread only.
    void Forget(theme::NodeId id) noexcept;

private:
    // One way of drawing the content: its colours, blurred or not. A change of colours fades a new look in over the
    // old ones, which go once it has.
    struct Look {
        std::string colours;  // FormatMatrix of the matrix, empty for none
        bool blurs = false;
        float scale = 0;  // the pixels of the screen in one unit, as last shaped
        winrt::Microsoft::UI::Composition::ContainerVisual visual{nullptr};
        winrt::Microsoft::UI::Composition::SpriteVisual sharp{nullptr};
        winrt::Microsoft::UI::Composition::SpriteVisual blurred{nullptr};
        // The content as it is, from the top of a scroller's footer down (kSharpFooters): nothing blurs it.
        winrt::Microsoft::UI::Composition::SpriteVisual below{nullptr};
        winrt::Microsoft::UI::Composition::CompositionBrush sharpBrush{nullptr};        // the content in its colours
        winrt::Microsoft::UI::Composition::CompositionEffectBrush blurBrush{nullptr};   // and blurred, when it blurs
    };

    // Held by HeldElement: the layers of ::before and ::after are Ampify's, and so are the grids around them.
    struct Entry {
        HeldElement<winrt::Microsoft::UI::Xaml::FrameworkElement> element;
        HeldElement<winrt::Microsoft::UI::Xaml::UIElement> clipped;   // cut away on screen: the element or its child
        HeldElement<winrt::Microsoft::UI::Xaml::UIElement> parent;    // the element's visual parent
        // Holds the copies as its child visual: the parent, or Ampify's grid beside the element (ownHost).
        HeldElement<winrt::Microsoft::UI::Xaml::UIElement> host;
        bool ownHost = false;
        bool lyrics = false;  // Apple's synced lines, which show only while Ampify asks (lyrics_overlay.hpp)
        HeldElement<winrt::Microsoft::UI::Xaml::UIElement> content;   // the element's child, drawn into the surface
        winrt::Microsoft::UI::Composition::CompositionClip clipBefore{nullptr};  // the element's clip before Ampify's
        winrt::Microsoft::UI::Composition::CompositionVisualSurface surface{nullptr};
        winrt::Microsoft::UI::Composition::CompositionSurfaceBrush copy{nullptr};   // the content, as it is
        winrt::Microsoft::UI::Composition::ContainerVisual layer{nullptr};          // the looks, the last on top
        // The copies' place from layout ("Offset"). An element moved by its composition Translation (the full-screen
        // lyrics, win/lyrics/lyrics_window.cpp) keeps its copies: expressions move the content inside them and the element's
        // sharp middle back by it, so the blurred edges stay at the edges of where the element is laid out.
        winrt::Microsoft::UI::Composition::CompositionPropertySet place{nullptr};
        std::vector<Look> looks;
        // A filtered scroller: its scrolling (the ScrollViewer's manipulation set) and its footer, found once laid out.
        // The footer's top in the scrolled content is the place's "Footer".
        winrt::Microsoft::UI::Composition::CompositionPropertySet scroll{nullptr};
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::UIElement> footer;
        winrt::event_token laidOut{};  // LayoutUpdated: a revoker holds the element weakly
        ImageFilter filter;   // the last written
        std::string text;     // as written, for Read
        std::uint64_t generation = 0;  // the write a finished easing belongs to
        bool clipPending = false;      // the copies fade in over the element, which is cut away once they have
        // The band of the element left on screen (its sharp middle, see ClipAway), as last set; none at first.
        winrt::Windows::Foundation::Rect kept{-1, -1, -1, -1};
        // Cut away by its XAML clip: its visual is refused (facade properties used on it), only its picture's is free.
        bool xamlClip = false;
        winrt::Microsoft::UI::Xaml::Media::RectangleGeometry xamlClipBefore{nullptr};
    };

    // A write the element could not take yet (Apple swapping its picture: two children for a moment), tried again at
    // its next layout, as no theme pass may follow.
    struct Pending {
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::UIElement> element;
        std::string text;
        double ms = 0;
        winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker laidOut;
    };
    void Retry(theme::NodeId id, const winrt::Microsoft::UI::Xaml::FrameworkElement& element, const std::string& text,
               double ms);
    static void ClipAway(Entry& entry);

    struct ClipAndContent {
        winrt::Microsoft::UI::Xaml::UIElement clipped{nullptr};
        winrt::Microsoft::UI::Xaml::UIElement content{nullptr};
        winrt::Microsoft::UI::Composition::Visual visual{nullptr};  // the clipped one's
        bool xamlClip = false;  // `visual` refused: the clipped one is cut by its XAML clip
    };
    static std::optional<ClipAndContent> ClipAndContentOf(const winrt::Microsoft::UI::Xaml::FrameworkElement& element);
    Entry* Start(theme::NodeId id, const winrt::Microsoft::UI::Xaml::FrameworkElement& element, bool clip);
    Look MakeLook(Entry& entry, const ImageFilter& filter, bool blurs);
    void AddLook(Entry& entry, Look look, float blur);
    void Place(Entry& entry);
    void Shape(Entry& entry, Look& look, BlurEdges edges);
    static void CutAtFooter(const Entry& entry, Look& look);
    static void FollowFooter(Entry& entry);
    void Animate(theme::NodeId id, Entry& entry, const ImageFilter& filter, double ms);
    void Settle(theme::NodeId id, Entry& entry);
    winrt::Microsoft::UI::Composition::CompositionEffectFactory Factory(const std::string& key,
                                                                         const ImageFilter& filter, bool blurs);
    static bool Gone(theme::NodeId id, const Entry& entry);
    static void GiveBack(Entry& entry) noexcept;

    theme::ElementTable<Pending> m_pending;
    theme::ElementTable<Entry> m_entries;
    // Filtered before: a filter coming back fades in, as the hover's end. No table: it outlives the element's entry,
    // and only Forget takes an id out.
    std::set<theme::NodeId> m_seen;
    std::uint64_t m_writes = 0;  // numbers every write across entries: a finished easing ends only its own entry
    winrt::Microsoft::UI::Composition::Compositor m_compositor{nullptr};
    // Compiled once per compositor and kind of look: "blur" or "sharp", then the colours.
    std::map<std::string, winrt::Microsoft::UI::Composition::CompositionEffectFactory> m_factories;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);  // the handlers do nothing once this is gone
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
