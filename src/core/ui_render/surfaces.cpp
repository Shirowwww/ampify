#include "surfaces.hpp"

#include <algorithm>
#include <set>

#include "render_tree.hpp"

namespace ampify::uirender {

namespace {

std::string KeyOf(SurfaceKind kind, const std::string& elementId, const std::string& id) {
    return std::string(SurfaceKindName(kind)) + "|" + elementId + "|" + id;
}

Surface FromSlot(SurfaceKind kind, const UiSlot& slot, const std::string& id, const UiModel& model) {
    Surface surface;
    surface.kind = kind;
    surface.elementId = slot.elementId;
    surface.id = id;
    surface.key = KeyOf(kind, slot.elementId, id);
    // An unnamed popup ("#2") gets the node id "popup-open-2".
    std::string forNode = !id.empty() && id[0] == '#' ? "open-" + id.substr(1) : id;
    if (kind == SurfaceKind::Fullscreen) forNode = "main";  // the same AutomationIds from one session to the next
    surface.nodeId = SurfaceNodeId(SurfaceKindName(kind), forNode);
    surface.tree = slot.tree;
    surface.title = model.Title(slot.elementId).value_or("");
    return surface;
}

std::string Signature(const Surface& surface) {
    if (surface.kind == SurfaceKind::Control) {
        std::string kinds;
        for (const std::string& kind : surface.control.kinds) kinds += kind + ",";
        return surface.control.placement + "\n" + surface.control.label + "\n" + surface.control.icon + "\n" +
               (surface.control.clickable ? "click " : "show ") + std::to_string(surface.control.parent) + "\n" +
               (surface.control.active ? "on" : "off") + (surface.control.disabled ? " disabled\n" : "\n") + kinds +
               "\n" + std::to_string(surface.control.markFrom) + " " + std::to_string(surface.control.markTo) + "\n" +
               surface.control.beside + (surface.control.player ? "\nplayer" : "");
    }
    return surface.title + "\n" + surface.tree.Dump();
}

}  // namespace

const char* SurfaceKindName(SurfaceKind kind) {
    switch (kind) {
        case SurfaceKind::Panel: return "panel";
        case SurfaceKind::Page: return "page";
        case SurfaceKind::Popup: return "popup";
        case SurfaceKind::Control: return "control";
        case SurfaceKind::Fullscreen: return "fullscreen";
    }
    return "panel";
}

bool ReadingBudget::Take(Clock::time_point now) {
    if (now < Next()) return false;
    m_last = now;
    m_full = std::max(m_full, now) + kSteady;
    return true;
}

ReadingBudget::Clock::time_point ReadingBudget::Next() const {
    return std::max(m_last + kShortest, m_full - (kBurst - 1) * kSteady);
}

SurfaceChanges SurfaceTracker::Poll(const UiModel& model) {
    // A model that did not move since the last reading changed nothing: its trees are not copied and printed again.
    const std::uint64_t version = model.Version();
    if (m_polled && version == m_version) return {};
    m_polled = true;
    m_version = version;

    std::vector<Surface> now;
    for (const UiSlot& slot : model.Panels()) now.push_back(FromSlot(SurfaceKind::Panel, slot, slot.id, model));
    for (const UiSlot& slot : model.Pages()) now.push_back(FromSlot(SurfaceKind::Page, slot, slot.id, model));
    std::map<std::string, int> unnamed;  // element -> unnamed popups seen so far
    for (const UiSlot& slot : model.Popups()) {
        std::string id = slot.id;
        if (id.empty()) id = "#" + std::to_string(++unnamed[slot.elementId]);
        now.push_back(FromSlot(SurfaceKind::Popup, slot, id, model));
    }
    if (std::optional<UiSlot> fullscreen = model.Fullscreen()) {
        now.push_back(FromSlot(SurfaceKind::Fullscreen, *fullscreen, fullscreen->id, model));
    }
    for (const UiControl& control : model.Controls()) {
        Surface surface;
        surface.kind = SurfaceKind::Control;
        surface.elementId = control.elementId;
        surface.id = std::to_string(control.id);
        surface.key = KeyOf(SurfaceKind::Control, control.elementId, surface.id);
        surface.control = control;
        now.push_back(std::move(surface));
    }

    SurfaceChanges changes;
    std::map<std::string, std::string> signatures;
    std::set<std::string> present;
    for (Surface& surface : now) {
        std::string signature = Signature(surface);
        auto previous = m_signatures.find(surface.key);
        if (previous == m_signatures.end()) {
            surface.revision = ++m_revision;
            changes.added.push_back(surface);
        } else if (previous->second != signature) {
            surface.revision = ++m_revision;
            changes.changed.push_back(surface);
        } else {
            for (const Surface& old : m_current) {
                if (old.key == surface.key) surface.revision = old.revision;
            }
        }
        signatures[surface.key] = std::move(signature);
        present.insert(surface.key);
    }
    for (const Surface& old : m_current) {
        if (present.count(old.key)) continue;
        Surface gone;
        gone.kind = old.kind;
        gone.elementId = old.elementId;
        gone.id = old.id;
        gone.key = old.key;
        gone.nodeId = old.nodeId;
        changes.removed.push_back(std::move(gone));
    }

    std::optional<std::pair<std::string, std::string>> route = model.Route();
    std::uint64_t serial = model.RouteSerial();
    if (route && (route != m_route || serial != m_routeSerial)) changes.route = route;
    m_route = route;
    m_routeSerial = serial;
    std::uint64_t requests = model.ApplePlayerRequests();
    changes.applePlayer = requests != m_applePlayerRequests;
    m_applePlayerRequests = requests;
    UiPlaybarHover hover = model.PlaybarHover();
    if (hover.serial != m_hoverSerial) changes.hover = hover;
    m_hoverSerial = hover.serial;
    UiAudioBadge badge = model.AudioBadge();
    if (badge.serial != m_audioBadgeSerial) changes.audioBadge = badge;
    m_audioBadgeSerial = badge.serial;
    auto [miniRequests, miniAction] = model.MiniPlayerRequest();
    if (miniRequests != m_miniRequests) changes.miniPlayerAction = miniAction;
    m_miniRequests = miniRequests;
    auto [goToRequests, goToTarget] = model.GoToRequest();
    if (goToRequests != m_goToRequests) changes.goTo = goToTarget;
    m_goToRequests = goToRequests;
    auto [playlistRequests, playlist] = model.PlaylistPageRequest();
    if (playlistRequests != m_playlistRequests) changes.playlistPage = playlist;
    m_playlistRequests = playlistRequests;
    UiMiniPlayer mini = model.MiniPlayer();
    if (mini.serial != m_miniPlayerSerial) changes.miniPlayer = mini;
    m_miniPlayerSerial = mini.serial;
    UiAnimatedCover cover = model.AnimatedCover();
    if (cover.serial != m_animatedCoverSerial) changes.animatedCover = cover;
    m_animatedCoverSerial = cover.serial;

    m_current = std::move(now);
    m_signatures = std::move(signatures);
    return changes;
}

}  // namespace ampify::uirender
