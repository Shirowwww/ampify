// The walk of the live tree: the whole of it, or the rows built since the last one.

#if defined(AMPIFY_WITH_XAML)

#include "xaml_backend.hpp"
#include "xaml_backend_detail.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "../../core/player/now_playing.hpp"
#include "../../core/theme/selector.hpp"
#include "../../core/theme/tree_part.hpp"
#include "../../core/ui_render/render_tree.hpp"
#include "../apple/blended_video.hpp"
#include "../apple/playing_bars.hpp"
#include "../artwork/artwork_cap.hpp"
#include "../artwork/artwork_passthrough.hpp"
#include "../player/player_controls.hpp"
#include "../theme/mix_glow.hpp"
#include "../ui/ui_renderer_playing.hpp"
#include "xaml_host.hpp"
#include "../../core/ui/apple_names.hpp"
#include "../../core/ui/own_names.hpp"

namespace ampify::win {

using namespace xaml_detail;

namespace {

// The header of a playlist's page, an album's or an editorial playlist's of Apple (.album-header in builtins.cpp).
bool IsPageHeader(const std::string& name) {
    return name == "ContainerDetailHeaderLockupRegularContent" || name == "AlbumDetailHeaderLockupContent" ||
           name == "PlaylistDetailHeaderLockupContent";
}

theme::NodeId IdOf(const xaml::DependencyObject& object) {
    return reinterpret_cast<std::uint64_t>(winrt::get_abi(object));
}

}  // namespace

struct XamlTreeBackend::Pending {
    xaml::DependencyObject object;
    int parent;
    int depth;
    int position;
    int siblings;
    bool player = false;        // in one of Apple's player windows
    bool panelArtwork = false;  // the song's cover in a panel of Ampify's, alone: its panel is not a theme's
};

// One walk: the elements still to read, those read, and what Ampify looks for on the way.
struct XamlTreeBackend::Walk {
    std::vector<Pending> stack;  // preorder: an element is listed before its children, as the engine expects
    std::vector<theme::NodeInfo> nodes;
    std::set<void*> popupsSeen;  // a popup of the window's tree, reached there first, is not walked twice
    std::set<theme::NodeId> decorPanels;  // their ::before and ::after images are left out, so no selector meets them
    std::vector<int> playingBars;  // the visible Grid#NowPlayingIndicator of list rows (MarkPlayingRows)
    std::vector<int> litDots;      // the lit dots under Apple's mode buttons (MarkCheckedByDot)
    std::vector<xaml::FrameworkElement> dancing;  // Apple's bars beside a song, on every row (SetPlayingBars)
    std::vector<xaml::FrameworkElement> videos;   // what draws Apple's moving artworks (BlendVideos)
    int lcdDepth = -1;
    xaml::FrameworkElement lcdArtwork{nullptr};  // the play bar's HoverGrid#ThumbnailHoverGrid (KeepArtworkPassthrough)
    xaml::FrameworkElement paneRoot{nullptr};    // the sidebar's Grid#PaneRoot, for the same
    int paneDepth = -1;                          // its depth while the walk is inside it
    std::vector<xaml::FrameworkElement> paneButtons;  // Ampify's own buttons in it (header entry, pin), for the same
    int headerDepth = -1;
    media::ImageSource artwork{nullptr};
    controls::Image artworkImage{nullptr};
    controls::Image pageImage{nullptr};
};

std::vector<theme::NodeInfo> XamlTreeBackend::Snapshot() {
    m_elements.clear();
    m_held.clear();
    m_last = {};

    if (WindowClosed()) return {};
    xaml::Window window = m_window.get();  // the window of m_role, from AMP.Utils (Attach)
    if (!window) window = AppWindowOf(m_role);
    if (!window) return {};
    xaml::UIElement content = window.Content();
    if (!content) return {};
    // A popup this pass finds first may still be filling in: it gets its passes as if the check had found it. A popup
    // torn down meanwhile can throw: the walk of the window still runs.
    try {
        if (m_pass) WatchPopups(content);
        if (LearnPopups(content.XamlRoot())) SchedulePass(1);
    } catch (...) {
    }

    Walk walk = NewWalk();
    AddRoots(walk, window, content);
    // :idle. A first song changes the play bar, and that change asks for a pass, so the times come back with it.
    m_idle = CurrentNowPlaying().trackKey.empty();
    WalkTree(walk);
    if (m_role == WindowRole::Main) {
        KeepArtworkCaps();  // its map belongs to the main window's thread
        KeepArtworkPassthrough(walk.lcdArtwork, walk.paneRoot, walk.paneButtons);
        KeepVeilOnArtwork(walk.lcdArtwork);
        SetPlayingBars(std::move(walk.dancing));
        BlendVideos(walk.videos);
    }
    SweepGone();
    FollowArtwork(walk.artworkImage, walk.artwork);
    if (walk.artworkImage) {
        FollowArtworkImage(walk.artworkImage);
        SampleArtwork(walk.artworkImage);
    }
    if (walk.pageImage) SampleArtwork(walk.pageImage, kPageArtworkPrefix);
    if (m_rowsPass) m_last.nodes = walk.nodes;
    return std::move(walk.nodes);
}

// A row of a list that scrolls, or a shelf of a page, is read again whole; the rows around it keep what the last
// snapshot said of them, at their new place. An element outside the lists is seen by the whole pass that follows.
const theme::TreePart* XamlTreeBackend::SnapshotRows() {
    const std::vector<winrt::weak_ref<xaml::DependencyObject>> changed = std::exchange(m_changedRows, {});
    if (WindowClosed() || m_last.nodes.empty()) return nullptr;
    std::unordered_set<theme::NodeId> rows;
    std::unordered_map<theme::NodeId, xaml::DependencyObject> panels;
    for (const auto& weak : changed) {
        xaml::DependencyObject row = weak.get();
        xaml::DependencyObject panel = row ? media::VisualTreeHelper::GetParent(row) : nullptr;
        if (!panel) continue;  // not in the tree yet, or out of it already
        rows.insert(IdOf(row));
        panels.emplace(IdOf(panel), panel);
    }
    // A panel the last snapshot did not hold is inside a new row, which is read whole. Otherwise the list itself is new.
    for (auto it = panels.begin(); it != panels.end();) {
        if (m_elements.count(it->first)) {
            ++it;
            continue;
        }
        xaml::DependencyObject above = it->second;
        while (above && !rows.count(IdOf(above)) && !m_elements.count(IdOf(above))) {
            above = media::VisualTreeHelper::GetParent(above);
        }
        if (above && !rows.count(IdOf(above))) return nullptr;
        it = panels.erase(it);
    }

    Walk walk = NewWalk();
    std::vector<theme::PanelRows> read;
    const std::vector<theme::NodeInfo>& last = m_last.nodes;
    for (std::size_t index = 0; index < last.size() && !panels.empty(); index++) {
        auto panel = panels.find(last[index].id);
        if (panel == panels.end()) continue;
        std::unordered_set<theme::NodeId> before;
        for (std::size_t in = index + 1; in < last.size() && last[in].parent >= static_cast<int>(index); in++) {
            if (last[in].parent == static_cast<int>(index)) before.insert(last[in].id);
        }
        read.push_back(ReadRows(walk, panel->second, rows, before));
        panels.erase(panel);
    }
    if (m_role == WindowRole::Main) {
        AddPlayingBars(walk.dancing);
        BlendVideos(walk.videos);
    }
    theme::ReplaceRows(m_last, std::move(read));
    return &m_last;
}

theme::PanelRows XamlTreeBackend::ReadRows(Walk& walk, const xaml::DependencyObject& panel,
                                           const std::unordered_set<theme::NodeId>& changed,
                                           const std::unordered_set<theme::NodeId>& before) {
    theme::PanelRows rows{IdOf(panel), {}};
    const int count = media::VisualTreeHelper::GetChildrenCount(panel);
    for (int i = 0; i < count; i++) {
        xaml::DependencyObject child = media::VisualTreeHelper::GetChild(panel, i);
        const theme::NodeId id = IdOf(child);
        if (!changed.count(id) && before.count(id)) {
            rows.rows.push_back({id, {}});
            continue;
        }
        if (walk.decorPanels.count(rows.panel) && IsDecor(child)) continue;
        walk.stack.push_back({child, -1, 0, 0, 1});
        WalkTree(walk);
        // Empty for an element of Ampify's own, which no selector meets.
        if (!walk.nodes.empty()) rows.rows.push_back({id, std::exchange(walk.nodes, {})});
    }
    return rows;
}

XamlTreeBackend::Walk XamlTreeBackend::NewWalk() const {
    Walk walk;
    for (const auto& [key, decor] : m_decors) walk.decorPanels.insert(key.first);
    return walk;
}

// The window's content comes first, then each popup as a root of its own.
void XamlTreeBackend::AddRoots(Walk& walk, const xaml::Window& window, const xaml::UIElement& content) {
    if (m_role == WindowRole::Main) {
        for (const controls::Border& frame : playing_views::PanelArtworks()) walk.stack.push_back({frame, -1, 0, 0, 1, false, true});
    }
    for (auto it = m_popups.rbegin(); it != m_popups.rend(); ++it) {
        if (primitives::Popup popup = it->get()) walk.stack.push_back({popup, -1, 0, 0, 1});
    }
    // Apple's full-screen player is a window of its own on this same thread: its content is a root as well, so themes
    // reach it. A window on another thread (the mini player) cannot be walked from here: it has a backend of its own.
    for (WindowRole role : {WindowRole::Player, WindowRole::Mini}) {
        if (m_role != WindowRole::Main) break;
        try {
            xaml::Window other = AppWindowOf(role);
            if (!other || other == window || !other.DispatcherQueue().HasThreadAccess()) continue;
            if (xaml::UIElement root = other.Content()) walk.stack.push_back({root, -1, 0, 0, 1, true});
        } catch (...) {
            // A window of another thread, or one closing, is not walked.
        }
    }
    // A player window's own content stays a player's tree: only selectors that name the player reach it, as above.
    walk.stack.push_back({content, -1, 0, 0, 1, m_role != WindowRole::Main});
}

// Reads what the stack holds, and marks what one element says of those above it.
void XamlTreeBackend::WalkTree(Walk& walk) {
    while (!walk.stack.empty()) {
        Pending item = std::move(walk.stack.back());
        walk.stack.pop_back();
        auto popup = item.object.try_as<primitives::Popup>();
        if (popup && !walk.popupsSeen.insert(winrt::get_abi(popup.as<winrt::Windows::Foundation::IUnknown>())).second) continue;
        if (IsStandIn(item.object)) continue;  // it bears a moved element's name: no selector must meet it
        std::optional<theme::NodeInfo> node = ReadNode(walk, item);
        if (!node) continue;
        const theme::NodeId id = node->id;
        const int index = static_cast<int>(walk.nodes.size());
        LookFor(walk, item, *node, index);
        walk.nodes.push_back(*std::move(node));
        if (!item.panelArtwork) AddChildren(walk, item, id, index, popup);
    }
    theme::MarkPlayingRows(walk.nodes, walk.playingBars);
    if (m_watchStates) theme::MarkSelectedPresenters(walk.nodes);
    if (m_watchStates) theme::MarkCheckedByDot(walk.nodes, walk.litDots);
    walk.playingBars.clear();
    walk.litDots.clear();
}

// Nothing for an element that stays out of the themes.
std::optional<theme::NodeInfo> XamlTreeBackend::ReadNode(Walk& walk, const Pending& item) {
    theme::NodeInfo node;
    node.id = IdOf(item.object);
    node.fullType = Utf8(winrt::get_class_name(item.object));
    node.type = ShortName(node.fullType);
    if (auto element = item.object.try_as<xaml::FrameworkElement>()) node.name = Utf8(element.Name());
    // Apple Music 1.1792 gives its sidebar entries no x:Name but a stable AutomationId (Sidebar_Home...): that
    // stands for the name, so NavigationViewItem#Sidebar_Home and sidebar.json reach them in every language.
    if (node.name.empty() && item.object.try_as<controls::NavigationViewItemBase>()) {
        node.name = Utf8(xaml::Automation::AutomationProperties::GetAutomationId(item.object));
    }
    if (item.panelArtwork) node.name = uirender::kPanelArtworkName;
    if (node.type == "BouncyBarControl") walk.dancing.push_back(item.object.as<xaml::FrameworkElement>());
    if (node.type == "MediaPlayerPresenter") walk.videos.push_back(item.object.as<xaml::FrameworkElement>());
    // Ampify's app pages sit beside Apple's frame but stay out of themes, as when they lived in a popup: the kit
    // renderer owns their values.
    if (node.name == own_ui::kPageHost || node.name == kLargeArtworkLoaderName || node.name == kEffectHostName ||
        node.name == kMixLayerName || node.name == kMixLabelName) {
        return std::nullopt;
    }
    if (auto text = item.object.try_as<controls::TextBlock>()) node.icon = IsIconText(text.Text());
    if (auto panel = item.object.try_as<controls::Panel>()) node.panel = TakesDecor(panel);
    if (m_watchStates) TakeStates(item.object, node);
    node.parent = item.parent;
    node.depth = item.depth;
    node.position = item.position;
    node.siblings = item.siblings;
    node.player = item.player;
    node.reborn = List(node.id, item.object);
    if (m_pass) Watch(item.object, node.id, node.type);
    return node;
}

// The play bar's artwork, the page's, the sidebar: the first of each, and what lights a row or a button up.
void XamlTreeBackend::LookFor(Walk& walk, const Pending& item, const theme::NodeInfo& node, int index) {
    // The play bar's artwork: the first Image#StaticArtwork under NowPlayingControl#LCD.
    if (walk.lcdDepth >= 0 && item.depth <= walk.lcdDepth) walk.lcdDepth = -1;
    if (node.name == apple_ui::kSongDisplay && node.type == "NowPlayingControl") walk.lcdDepth = item.depth;
    if (walk.lcdDepth >= 0 && !walk.lcdArtwork && !item.player && node.name == apple_ui::kSongDisplayArtwork) {
        walk.lcdArtwork = item.object.try_as<xaml::FrameworkElement>();
    }
    if (walk.paneDepth >= 0 && item.depth <= walk.paneDepth) walk.paneDepth = -1;
    if (!walk.paneRoot && !item.player && node.name == apple_ui::kSidebarPane) {
        walk.paneRoot = item.object.try_as<xaml::FrameworkElement>();
        if (walk.paneRoot) walk.paneDepth = item.depth;
    } else if (walk.paneDepth >= 0 && node.name.starts_with(own_ui::kPrefix)) {
        if (auto button = item.object.try_as<primitives::ButtonBase>()) walk.paneButtons.push_back(button);
    }
    if (walk.lcdDepth >= 0 && !walk.artwork && node.name == apple_ui::kArtworkPicture) {
        if (auto image = item.object.try_as<controls::Image>()) {
            walk.artwork = image.Source();
            walk.artworkImage = image;
        }
    }
    // The artwork of the album or playlist on screen: the first Image#StaticArtwork of its page's header.
    if (walk.headerDepth >= 0 && item.depth <= walk.headerDepth) walk.headerDepth = -1;
    if (node.type == "Grid" && IsPageHeader(node.name)) walk.headerDepth = item.depth;
    if (walk.headerDepth >= 0 && !walk.pageImage && node.name == apple_ui::kArtworkPicture) {
        walk.pageImage = item.object.try_as<controls::Image>();
    }

    if (node.name == apple_ui::kPlayingIndicator) {
        auto element = item.object.try_as<xaml::UIElement>();
        if (element && element.Visibility() == xaml::Visibility::Visible) walk.playingBars.push_back(index);
    }
    if (m_watchStates && node.name.size() > 3 && node.name.ends_with("Dot")) {
        if (auto dot = item.object.try_as<xaml::FrameworkElement>()) {
            if (DotLit(dot)) {
                walk.litDots.push_back(index);
                TintDot(dot);
            }
            WatchDot(dot, node.id);
        }
    }
}

void XamlTreeBackend::AddChildren(Walk& walk, const Pending& item, theme::NodeId id, int index,
                                  const primitives::Popup& popup) {
    int count = media::VisualTreeHelper::GetChildrenCount(item.object);
    if (walk.decorPanels.count(id)) {
        std::vector<xaml::DependencyObject> own;
        for (int i = 0; i < count; i++) {
            xaml::DependencyObject child = media::VisualTreeHelper::GetChild(item.object, i);
            if (!IsDecor(child)) own.push_back(child);
        }
        const int shown = static_cast<int>(own.size());
        for (int i = shown - 1; i >= 0; i--) {
            walk.stack.push_back({own[i], index, item.depth + 1, i, shown, item.player});
        }
    } else {
        for (int i = count - 1; i >= 0; i--) {
            walk.stack.push_back(
                {media::VisualTreeHelper::GetChild(item.object, i), index, item.depth + 1, i, count, item.player});
        }
    }
    // A popup's content is not one of its visual children.
    if (popup && count == 0) {
        if (xaml::UIElement child = popup.Child()) walk.stack.push_back({child, index, item.depth + 1, 0, 1, item.player});
    }
}

// Keeps a way back to the element. True when it took the address, so the id, of one that is gone: what Ampify remembers
// under that id is dropped.
bool XamlTreeBackend::List(theme::NodeId id, const xaml::DependencyObject& object) {
    winrt::weak_ref<xaml::DependencyObject> weak(object);
    const bool resolves = static_cast<bool>(weak.get());
    if (!resolves) m_held.insert_or_assign(id, object);
    m_elements.insert_or_assign(id, std::move(weak));
    // Of an element whose references are dead as soon as taken, nothing can be told: it is taken for the same one.
    if (!resolves) return false;
    const auto touched = m_touched.find(id);
    const auto hovered = m_hoverHandlers.find(id);
    if ((touched == m_touched.end() || touched->second.get() == object) &&
        (hovered == m_hoverHandlers.end() || hovered->second.element.get() == object)) {
        return false;
    }
    ForgetElement(id);
    return true;
}

void XamlTreeBackend::ForgetElement(theme::NodeId id) {
    m_touched.erase(id);
    if (m_hoverHandlers.erase(id)) m_hover.Forget(id, *this);
    for (auto it = m_written.lower_bound({id, std::string()}); it != m_written.end() && it->first.first == id;) {
        it = m_written.erase(it);
    }
    m_translations.erase(id);
    m_clipSizes.erase(id);
    ForgetMotion(id);
    SweepFollowers();
}

// The values Ampify keeps by element without a reference to it.
void XamlTreeBackend::ForgetMotion(theme::NodeId id) {
    m_templates.erase(id);
    m_transitions.erase(id);
    m_transitionOriginals.erase(id);
    m_facadeTransforms.erase(id);
    m_facadeOrigins.erase(id);
    m_storyDurations.erase(id);
    m_storyTransforms.erase(id);
    m_stories.erase(id);
}

void XamlTreeBackend::SweepFollowers() {
    m_paneCorners.Sweep();
    m_gradientFit.Sweep();
    m_ownColours.Sweep();
    m_blur.Sweep();
    m_widthGlides.Sweep();
}

// What Ampify remembers of destroyed elements cannot be used any more: a long session stays small.
void XamlTreeBackend::SweepGone() {
    for (auto it = m_written.begin(); it != m_written.end();) {
        if (it->second.element.get()) {
            ++it;
            continue;
        }
        m_translations.erase(it->first.first);
        m_clipSizes.erase(it->first.first);
        it = m_written.erase(it);
    }
    // A part rebuilt by its template leaves its control behind: the keys it held there go back to Apple Music's.
    std::vector<std::pair<theme::NodeId, std::string>> gone;
    for (const auto& [entry, held] : m_heldStates) {
        if (!held.element.get()) gone.push_back(entry);
    }
    for (const auto& [id, property] : gone) ReleaseStates(id, property);
    std::erase_if(m_checked, [](const auto& entry) { return !entry.second.control.get(); });
    std::erase_if(m_watched, [](const auto& entry) { return !entry.second.get(); });
    std::erase_if(m_stateWatched, [](const auto& entry) { return !entry.second.get(); });
    std::erase_if(m_touched, [this](const auto& entry) {
        if (entry.second.get()) return false;
        if (!m_elements.count(entry.first)) ForgetMotion(entry.first);
        return true;
    });
    DropDeadHolds();
    SweepFollowers();
    std::erase_if(m_decors, [this](const auto& entry) {
        if (entry.second.panel.get()) return false;
        m_bars.Drop(entry.second.picture);
        ForgetDecor(entry.second.imageId);
        return true;
    });
    for (auto it = m_hoverHandlers.begin(); it != m_hoverHandlers.end();) {
        if (it->second.element.get()) {
            ++it;
            continue;
        }
        m_hover.Forget(it->first, *this);
        it = m_hoverHandlers.erase(it);
    }
    m_animations.Sweep([this](theme::NodeId id) {
        return std::any_of(m_decors.begin(), m_decors.end(), [id](const auto& entry) { return entry.second.imageId == id; });
    });
}

// :checked, :selected and :disabled as the control says them. A change of toggle or selection asks for a pass at once;
// a control that turns disabled is seen at the next pass (watching IsEnabled would put a handler on every control).
void XamlTreeBackend::TakeStates(const xaml::DependencyObject& object, theme::NodeInfo& node) {
    xaml::DependencyProperty watched{nullptr};
    if (auto toggle = object.try_as<primitives::ToggleButton>()) {
        auto checked = toggle.IsChecked();
        node.checked = checked && checked.Value();
        watched = primitives::ToggleButton::IsCheckedProperty();
    } else if (auto toggleSwitch = object.try_as<controls::ToggleSwitch>()) {
        node.checked = toggleSwitch.IsOn();
        watched = controls::ToggleSwitch::IsOnProperty();
    } else if (auto item = object.try_as<primitives::SelectorItem>()) {
        node.selected = item.IsSelected();
        watched = primitives::SelectorItem::IsSelectedProperty();
    } else if (auto entry = object.try_as<controls::NavigationViewItemBase>()) {
        node.selected = entry.IsSelected();
        watched = controls::NavigationViewItemBase::IsSelectedProperty();
    }
    if (auto control = object.try_as<controls::Control>()) node.disabled = !control.IsEnabled();
    node.idle = m_idle;
    if (!watched) return;
    if (auto known = m_stateWatched.find(node.id); known != m_stateWatched.end() && known->second.get() == object) return;
    std::weak_ptr<bool> alive = m_alive;
    try {
        object.RegisterPropertyChangedCallback(watched, [this, alive](xaml::DependencyObject const&, xaml::DependencyProperty const&) {
            // The handler runs inside Apple Music's XAML: SchedulePass lets nothing escape, and the weak pointer makes
            // it do nothing once the backend is gone, as for the other watchers.
            if (!alive.expired() && m_watchStates) SchedulePass(0);
        });
        m_stateWatched[node.id] = winrt::make_weak(object);
    } catch (...) {
        // A control being torn down refuses the callback: its state is read again at the next pass.
    }
}

// A mode button's dot asks for a pass when Apple lights or clears it: its fill (replaced, or its colour changed),
// opacity or visibility. Once per dot, as TakeStates.
void XamlTreeBackend::WatchDot(const xaml::FrameworkElement& dot, theme::NodeId id) {
    if (auto known = m_stateWatched.find(id); known != m_stateWatched.end() && known->second.get() == dot) return;
    std::weak_ptr<bool> alive = m_alive;
    auto changed = [this, alive](xaml::DependencyObject const&, xaml::DependencyProperty const&) {
        if (!alive.expired() && m_watchStates) SchedulePass(0);
    };
    try {
        dot.RegisterPropertyChangedCallback(xaml::UIElement::OpacityProperty(), changed);
        dot.RegisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), changed);
        if (auto shape = dot.try_as<xaml::Shapes::Shape>()) {
            shape.RegisterPropertyChangedCallback(xaml::Shapes::Shape::FillProperty(), changed);
            if (auto fill = shape.Fill().try_as<media::SolidColorBrush>()) {
                fill.RegisterPropertyChangedCallback(media::SolidColorBrush::ColorProperty(), changed);
            }
        }
        m_stateWatched[id] = winrt::make_weak(dot.as<xaml::DependencyObject>());
    } catch (...) {
        // A dot being torn down refuses the callback: it is read again at the next pass.
    }
}

// A lit dot keeps the brush its visual state read before the theme's accent came. The brush itself takes the accent: a
// Fill set on the dot would outlive the state and leave it lit once the mode is off.
void XamlTreeBackend::TintDot(const xaml::FrameworkElement& dot) {
    auto accent = m_ownBrushes.find(kAccentKey);
    if (!m_addedKeys.count(kAccentKey) || accent == m_ownBrushes.end() || !accent->second) return;
    auto shape = dot.try_as<xaml::Shapes::Shape>();
    auto fill = shape ? shape.Fill().try_as<media::SolidColorBrush>() : nullptr;
    if (!fill || fill == accent->second || fill.Color() == accent->second.Color()) return;
    const bool known = std::any_of(m_dotBrushes.begin(), m_dotBrushes.end(), [&](const auto& kept) { return kept.first == fill; });
    if (!known) m_dotBrushes.emplace_back(fill, fill.Color());
    fill.Color(accent->second.Color());
}

// The theme's accent is gone: the dots' brushes take Apple's colour back.
void XamlTreeBackend::GiveBackDots() {
    for (const auto& [brush, colour] : m_dotBrushes) brush.Color(colour);
    m_dotBrushes.clear();
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
