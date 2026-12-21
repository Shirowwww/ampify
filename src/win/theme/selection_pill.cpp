#if defined(AMPIFY_WITH_XAML)

#include "selection_pill.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

#include "../system/win_common.hpp"
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/xaml_ending.hpp"
#include "../xaml/xaml_host.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace comp = winrt::Microsoft::UI::Composition;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
using winrt::Windows::Foundation::Numerics::float3;

constexpr std::wstring_view kPillName = L"SelectionIndicator";
constexpr int kSearchDepth = 40;
constexpr int kPillDepth = 26;  // the pills sit 14 to 20 levels under the pane's grid (1.1792, nested groups)
constexpr int kRootReach = 8;   // from a pill's holder up to its entry: 4 levels in the sidebar, 3 in a row of tabs

// Depth-first, the first element under `parent` that is a T, named `name` when one is given.
template <typename T>
T FindFirst(const xaml::DependencyObject& parent, std::wstring_view name, int depth) {
    if (!parent || depth <= 0) return nullptr;
    const int count = media::VisualTreeHelper::GetChildrenCount(parent);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(parent, i);
        if (auto found = child.try_as<T>()) {
            auto element = child.try_as<xaml::FrameworkElement>();
            if (name.empty() || (element && element.Name() == name)) return found;
        }
        if (T deeper = FindFirst<T>(child, name, depth - 1)) return deeper;
    }
    return nullptr;
}

// The pills of the entries shown under `parent`, an entry of a folded group left out, and of those the ones lit: the
// chosen entry's, and while WinUI moves it, the one before. A theme may hide them (Cupertino colours the entry
// instead): those are left to WinUI.
void Pills(const xaml::DependencyObject& parent, int depth, std::vector<xaml::FrameworkElement>& shown,
           std::vector<xaml::FrameworkElement>& lit) {
    if (depth <= 0) return;
    const int count = media::VisualTreeHelper::GetChildrenCount(parent);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(parent, i);
        auto element = child.try_as<xaml::FrameworkElement>();
        if (element && element.Visibility() != xaml::Visibility::Visible) continue;
        if (element && element.Name() == kPillName) {
            shown.push_back(element);
            if (element.Opacity() != 0) lit.push_back(element);
            continue;
        }
        Pills(child, depth - 1, shown, lit);
    }
}

// Where an element is laid out in one of its parents. Unlike TransformToVisual, this leaves out every animation and
// transform: a pill on its way, an entry a theme shifts under the pointer.
float3 PlaceIn(const xaml::DependencyObject& parent, const xaml::DependencyObject& element) {
    float3 place{};
    for (xaml::DependencyObject at = element; at && at != parent; at = media::VisualTreeHelper::GetParent(at)) {
        if (auto part = at.try_as<xaml::UIElement>()) place += part.ActualOffset();
    }
    return place;
}

// The entry of the pill is the selected one. IsChildSelected says nothing: it is true for every entry (WinUI 3.2.3).
bool InChosenEntry(const xaml::FrameworkElement& pill) {
    xaml::DependencyObject at = pill;
    for (int i = 0; at && i < kRootReach + 2; i++) {
        if (auto entry = at.try_as<controls::NavigationViewItem>()) return entry.IsSelected();
        at = media::VisualTreeHelper::GetParent(at);
    }
    return false;
}

// Ends WinUI's move of a pill where WinUI itself ends it: in place, shown or not.
void Rest(const xaml::UIElement& pill, float opacity) {
    comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(pill);
    for (const wchar_t* moved : {L"Offset.X", L"Offset.Y", L"Scale.X", L"Scale.Y", L"Opacity"}) {
        visual.StopAnimation(moved);
    }
    visual.Offset({0, 0, 0});
    visual.Scale({1, 1, 1});
    visual.Opacity(opacity);
    pill.Opacity(opacity);
}

// Stops WinUI's crossing move of a pill, which an entry's corners cut, and keeps its fade, if any.
void Still(const xaml::UIElement& pill) {
    comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(pill);
    for (const wchar_t* moved : {L"Offset.X", L"Offset.Y", L"Scale.X", L"Scale.Y"}) visual.StopAnimation(moved);
    visual.Offset({0, 0, 0});
    visual.Scale({1, 1, 1});
}

// NavigationView::PlayIndicatorAnimations: in 200 ms the pill stretches from the old place, `from` away, over the whole
// way to its own, then its far end follows until 600 ms. The pill is `length` long and starts at `start` in `path`.
void Run(const controls::Grid& path, float from, float start, float length, bool top) {
    constexpr float kStretched = 0.333f;
    constexpr std::chrono::milliseconds kWhole{600};
    using Hosting = xaml::Hosting::ElementCompositionPreview;
    Hosting::SetIsTranslationEnabled(path, true);
    comp::Visual visual = Hosting::GetElementVisual(path);
    comp::Compositor compositor = visual.Compositor();
    comp::StepEasingFunction step = compositor.CreateStepEasingFunction();
    step.IsFinalStepSingleFrame(true);
    const float waits = from < 0 ? start : start + length;  // the end that stays while the pill stretches
    const float follows = from < 0 ? start + length : start;

    comp::ScalarKeyFrameAnimation place = compositor.CreateScalarKeyFrameAnimation();
    place.InsertKeyFrame(0, from);
    place.InsertKeyFrame(kStretched, 0, step);
    place.Duration(kWhole);
    comp::ScalarKeyFrameAnimation fixed = compositor.CreateScalarKeyFrameAnimation();
    fixed.InsertKeyFrame(0, waits);
    fixed.InsertKeyFrame(kStretched, follows, step);
    fixed.Duration(kWhole);
    comp::ScalarKeyFrameAnimation scale = compositor.CreateScalarKeyFrameAnimation();
    scale.InsertKeyFrame(0, 1);
    scale.InsertKeyFrame(kStretched, std::abs(from) / length + 1,
                         compositor.CreateCubicBezierEasingFunction({0.9f, 0.1f}, {1.0f, 0.2f}));
    scale.InsertKeyFrame(1, 1, compositor.CreateCubicBezierEasingFunction({0.1f, 0.9f}, {0.2f, 1.0f}));
    scale.Duration(kWhole);

    visual.StartAnimation(top ? L"Translation.X" : L"Translation.Y", place);
    visual.StartAnimation(top ? L"CenterPoint.X" : L"CenterPoint.Y", fixed);
    visual.StartAnimation(top ? L"Scale.X" : L"Scale.Y", scale);
}

}  // namespace

std::shared_ptr<SelectionPill> SelectionPill::Follow(const controls::NavigationView& navigation) {
    auto followed = std::make_shared<SelectionPill>();
    followed->m_navigation = winrt::make_weak(navigation);
    std::weak_ptr<SelectionPill> weak = followed;
    followed->m_changed = navigation.SelectionChanged([weak](controls::NavigationView const& sender, auto&&) noexcept {
        try {
            if (auto live = weak.lock()) live->Changed(sender);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return followed;
}

void SelectionPill::Leave() noexcept {
    try {
        if (auto navigation = m_navigation.get(); navigation && m_changed) navigation.SelectionChanged(m_changed);
    } catch (...) {
        // The element may be torn down already.
    }
    m_changed = {};
    PutBack();
    EndFill();
    try {
        if (m_unplaced) m_unplaced.LayoutUpdated(std::exchange(m_laidOut, {}));
    } catch (...) {
    }
    m_unplaced = nullptr;
}

// WinUI started its move just before it says the selection changed: the old pill and the new one both show. With
// Windows' animation effects off it starts none, and only the new one does.
void SelectionPill::Changed(const controls::NavigationView& navigation) {
    const bool top = navigation.PaneDisplayMode() == controls::NavigationViewPaneDisplayMode::Top;
    auto entries = FindFirst<controls::Grid>(navigation, top ? L"TopNavGrid" : L"PaneContentGrid", kSearchDepth);
    std::vector<xaml::FrameworkElement> shown;
    std::vector<xaml::FrameworkElement> lit;
    if (entries) Pills(entries, kPillDepth, shown, lit);
    EndFill();
    const bool two = lit.size() == 2 && InChosenEntry(lit[0]) != InChosenEntry(lit[1]);
    if (!two) {
        PutBack();
        return;
    }
    const xaml::FrameworkElement& chosen = InChosenEntry(lit[0]) ? lit[0] : lit[1];
    const xaml::FrameworkElement& before = InChosenEntry(lit[0]) ? lit[1] : lit[0];

    // Clicks can come faster than layout passes: a holder put elsewhere since the last one has no place until then.
    if (m_unplaced) navigation.UpdateLayout();
    const float3 from = PlaceIn(entries, before);
    const float3 to = PlaceIn(entries, chosen);
    const float3 way = from - to;
    auto holder = media::VisualTreeHelper::GetParent(chosen).as<xaml::UIElement>();
    const float3 inHome = chosen.ActualOffset() + holder.ActualOffset();
    const float along = top ? way.x : way.y;
    const float across = top ? way.y : way.x;
    const float start = top ? inHome.x : inHome.y;
    const auto length = static_cast<float>(top ? chosen.ActualWidth() : chosen.ActualHeight());
    // The way runs along the pills of the entries between. Past an entry less or more indented, it would run through
    // that entry's icon or text: the pills move as WinUI moves them between levels (Fill).
    const auto lane = [top](const float3& place) { return top ? place.y : place.x; };
    const auto onWay = [top, low = std::min(top ? from.x : from.y, top ? to.x : to.y),
                        high = std::max(top ? from.x : from.y, top ? to.x : to.y)](const float3& place) {
        const float at = top ? place.x : place.y;
        return at > low + 0.5f && at < high - 0.5f;
    };
    const bool clear = std::none_of(shown.begin(), shown.end(), [&](const xaml::FrameworkElement& pill) {
        const float3 place = PlaceIn(entries, pill);
        return onWay(place) && std::abs(lane(place) - lane(to)) > 0.5f;
    });
    PutBack();
    // Between an entry and one of a group inside it, WinUI moves the pills so itself.
    if (std::abs(across) > 0.5f || std::abs(along) < 0.5f || !(length > 0)) return;
    if (!clear) {
        if (!top) Fill(before, chosen, along < 0);
        return;
    }
    if (!TakeOut(chosen)) return;
    Rest(before, 0);
    Rest(chosen, 1);
    auto batch = xaml::Hosting::ElementCompositionPreview::GetElementVisual(m_moving.path)
                     .Compositor()
                     .CreateScopedBatch(comp::CompositionBatchTypes::Animation);
    Run(m_moving.path, along, start, length, top);
    batch.End();
    std::weak_ptr<SelectionPill> weak = weak_from_this();
    batch.Completed([weak, run = m_run](auto&&, auto&&) noexcept {
        auto live = weak.lock();
        if (live && live->m_run == run && !XamlEnding()) live->PutBack();  // a later move has its own end
    });
}

// NavigationView::PlayIndicatorNonSameLevelAnimations, between entries of a column: over 600 ms the old pill drains
// towards the new entry and the new one fills from the side of the old one, each in its own entry. On their holders:
// WinUI resets the pills themselves when its own move ends. The old pill keeps WinUI's fade, which holds WinUI's move,
// and so its end, until 600 ms.
void SelectionPill::Fill(const xaml::FrameworkElement& before, const xaml::FrameworkElement& chosen, bool downward) {
    Still(before);
    Rest(chosen, 1);
    comp::Compositor compositor = xaml::Hosting::ElementCompositionPreview::GetElementVisual(chosen).Compositor();
    auto batch = compositor.CreateScopedBatch(comp::CompositionBatchTypes::Animation);
    for (const xaml::FrameworkElement& pill : {before, chosen}) {
        const bool leaving = pill == before;
        auto holder = media::VisualTreeHelper::GetParent(pill).as<xaml::FrameworkElement>();
        comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(holder);
        const auto height = static_cast<float>(holder.ActualHeight());
        // Draining down, the old pill shrinks to its bottom; filling down, the new one grows from its top.
        const bool fromBottom = leaving == downward;
        visual.CenterPoint({visual.CenterPoint().x, fromBottom ? height : 0, 0});
        comp::ScalarKeyFrameAnimation scale = compositor.CreateScalarKeyFrameAnimation();
        scale.InsertKeyFrame(0, leaving ? 1.0f : 0.0f);
        scale.InsertKeyFrame(1, leaving ? 0.0f : 1.0f);
        scale.Duration(std::chrono::milliseconds{600});
        visual.StartAnimation(L"Scale.Y", scale);
        m_filled.push_back(holder);
    }
    batch.End();
    std::weak_ptr<SelectionPill> weak = weak_from_this();
    batch.Completed([weak, run = ++m_run](auto&&, auto&&) noexcept {
        auto live = weak.lock();
        if (live && live->m_run == run && !XamlEnding()) live->EndFill();  // a later move has its own end
    });
}

void SelectionPill::EndFill() noexcept {
    for (const xaml::UIElement& holder : std::exchange(m_filled, {})) {
        try {
            comp::Visual visual = xaml::Hosting::ElementCompositionPreview::GetElementVisual(holder);
            visual.StopAnimation(L"Scale.Y");
            visual.Scale({1, 1, 1});
        } catch (...) {
            // The entry may be torn down already.
        }
    }
}

// The pill leaves its entry's rounded corners for the root of the entry. False when the entry is not as WinUI has it.
bool SelectionPill::TakeOut(const xaml::FrameworkElement& pill) {
    Moving moving;
    moving.pill = pill;
    auto holder = media::VisualTreeHelper::GetParent(pill).try_as<xaml::FrameworkElement>();
    moving.holder = holder;
    moving.home = holder ? media::VisualTreeHelper::GetParent(holder).try_as<controls::Panel>() : nullptr;
    if (!moving.home || !moving.home.Children().IndexOf(holder, moving.index)) return false;
    xaml::DependencyObject at = moving.home;
    for (int i = 0; at && !moving.root && i < kRootReach; i++) {
        xaml::DependencyObject parent = media::VisualTreeHelper::GetParent(at);
        if (parent && parent.try_as<controls::NavigationViewItem>()) moving.root = at.try_as<controls::Panel>();
        at = parent;
    }
    if (!moving.root || moving.root == moving.home) return false;
    const float3 place = PlaceIn(moving.root, moving.home);
    moving.path = controls::Grid();
    moving.path.Name(L"AMPIFY_PillPath");  // a theme's rule for an unnamed Grid must not meet it
    moving.path.IsHitTestVisible(false);
    moving.path.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    moving.path.VerticalAlignment(xaml::VerticalAlignment::Top);
    moving.path.Margin(xaml::Thickness{place.x, place.y, 0, 0});
    moving.path.Width(moving.home.ActualWidth());
    moving.path.Height(moving.home.ActualHeight());
    ++m_run;
    m_moving = std::move(moving);
    try {
        m_moving.home.Children().RemoveAt(m_moving.index);
        m_moving.path.Children().Append(m_moving.holder);
        m_moving.root.Children().Append(m_moving.path);
        Unplaced(m_moving.path);
        return true;
    } catch (...) {
        PutBack();  // cut as before, but there
        return false;
    }
}

void SelectionPill::PutBack() noexcept {
    Moving moving = std::exchange(m_moving, {});
    if (!moving.path) return;
    try {
        moving.path.Children().Clear();
        std::uint32_t at = 0;
        if (moving.root.Children().IndexOf(moving.path, at)) moving.root.Children().RemoveAt(at);
        moving.home.Children().InsertAt(std::min(moving.index, moving.home.Children().Size()), moving.holder);
        Unplaced(moving.home.as<xaml::FrameworkElement>());
    } catch (...) {
        // The entry may be torn down already.
    }
}

// LayoutUpdated comes after each layout pass of the whole tree, whatever element it is asked of.
void SelectionPill::Unplaced(const xaml::FrameworkElement& moved) noexcept {
    try {
        if (m_unplaced) return;
        m_unplaced = moved;
        std::weak_ptr<SelectionPill> weak = weak_from_this();
        m_laidOut = moved.LayoutUpdated([weak](auto&&, auto&&) noexcept {
            try {
                auto live = weak.lock();
                if (!live || !live->m_unplaced) return;
                live->m_unplaced.LayoutUpdated(std::exchange(live->m_laidOut, {}));
                live->m_unplaced = nullptr;
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    } catch (...) {
        m_unplaced = nullptr;
    }
}

std::atomic<bool> g_sidebarPill{true};  // apple.sidebarSelection, set from the settings' thread

void SetSidebarPill(bool crosses) noexcept {
    g_sidebarPill.store(crosses);
}

void KeepSidebarPill(Journal&) noexcept {
    // Never released: a static destructor would run after XAML shut down.
    struct State {
        winrt::weak_ref<controls::NavigationView> navigation;
        std::shared_ptr<SelectionPill> pill;
    };
    static auto* state = new State{};
    try {
        if (!g_sidebarPill.load()) {
            if (auto pill = std::exchange(state->pill, nullptr)) pill->Leave();
            state->navigation = {};
            return;
        }
        auto navigation = state->navigation.get();
        if (navigation && navigation.IsLoaded()) return;
        xaml::Window window = AppWindowOf(WindowRole::Main);
        xaml::UIElement content = window ? window.Content() : nullptr;
        navigation = content ? FindFirst<controls::NavigationView>(content, L"", kSearchDepth) : nullptr;
        if (!navigation) return;
        if (state->pill) state->pill->Leave();
        state->navigation = winrt::make_weak(navigation);
        state->pill = SelectionPill::Follow(navigation);
    } catch (...) {
        // Nothing may escape into Apple Music's XAML frame.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
