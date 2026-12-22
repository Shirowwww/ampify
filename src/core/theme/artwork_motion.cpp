#include "artwork_motion.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "easing.hpp"

namespace ampify::theme {

namespace {

constexpr std::size_t kMaxKeys = 128;
constexpr double kEarliestMs = -5000;
constexpr double kLatestMs = 10000;
constexpr double kMinScale = 0.5;
constexpr double kMaxScale = 2;
constexpr double kMaxShift = 200;
constexpr double kMaxTurn = 45;
constexpr double kStepMs = 40;     // between two points of a curve joined midway
constexpr double kFrameMs = 16;    // a pose nearer than that is as good as reached
constexpr double kApartMs = 1;     // the compositor wants its keyframes one after the other
constexpr EasingCurve kLinear{0, 0, 1, 1};
constexpr EasingCurve kSettle{0, 0, 0.58, 1};  // ease-out

// The number `name` of a keyframe, `fallback` when it is left out. False when it is something else.
bool ReadNumber(const Json& key, std::string_view name, double fallback, double low, double high, double& out) {
    const Json* value = key.Find(name);
    const double* number = value ? value->AsNumber() : &fallback;
    if (!number || !std::isfinite(*number)) return false;
    out = std::clamp(*number, low, high);
    return true;
}

std::optional<ArtworkKey> ReadKey(const Json& item, std::string& problem) {
    ArtworkKey key;
    if (!item.AsObject() || !item.Find("at")) {
        problem = "each keyframe is an object with at, in ms from now";
        return std::nullopt;
    }
    if (!ReadNumber(item, "at", 0, kEarliestMs, kLatestMs, key.atMs) ||
        !ReadNumber(item, "scale", 1, kMinScale, kMaxScale, key.pose.scale) ||
        !ReadNumber(item, "x", 0, -kMaxShift, kMaxShift, key.pose.x) ||
        !ReadNumber(item, "y", 0, -kMaxShift, kMaxShift, key.pose.y) ||
        !ReadNumber(item, "rotate", 0, -kMaxTurn, kMaxTurn, key.pose.rotate)) {
        problem = "at, scale, x, y and rotate are finite numbers";
        return std::nullopt;
    }
    if (const Json* easing = item.Find("easing")) {
        const std::string* name = easing->AsString();
        const std::optional<EasingCurve> curve = name ? NamedCurve(*name) : std::nullopt;
        if (!curve) {
            problem = "easing is linear, ease, ease-in, ease-out or ease-in-out";
            return std::nullopt;
        }
        key.easing = *curve;
    }
    return key;
}

ArtworkPose Between(const ArtworkPose& a, const ArtworkPose& b, double share) {
    const auto mix = [share](double from, double to) { return from + (to - from) * share; };
    return {mix(a.scale, b.scale), mix(a.x, b.x), mix(a.y, b.y), mix(a.rotate, b.rotate)};
}

ArtworkTimeline WithReturn(ArtworkTimeline timeline) {
    timeline.push_back({timeline.back().atMs + kArtworkReturnMs, ArtworkPose{}, kSettle});
    return timeline;
}

ArtworkPose Along(const ArtworkTimeline& keys, double ms) {
    if (ms <= keys.front().atMs) return keys.front().pose;
    const auto next = std::find_if(keys.begin(), keys.end(), [ms](const ArtworkKey& key) { return key.atMs > ms; });
    if (next == keys.end()) return keys.back().pose;
    const ArtworkKey& from = *(next - 1);
    return Between(from.pose, next->pose, EaseAt(next->easing, (ms - from.atMs) / (next->atMs - from.atMs)));
}

}  // namespace

std::optional<ArtworkTimeline> ReadArtworkTimeline(const Json& keyframes, std::string& problem) {
    const Json::Array* items = keyframes.AsArray();
    if (!items || items->empty() || items->size() > kMaxKeys) {
        problem = "keyframes is a list of 1 to " + std::to_string(kMaxKeys) + " poses";
        return std::nullopt;
    }
    ArtworkTimeline timeline;
    for (const Json& item : *items) {
        std::optional<ArtworkKey> key = ReadKey(item, problem);
        if (!key) return std::nullopt;
        timeline.push_back(*key);
    }
    std::stable_sort(timeline.begin(), timeline.end(),
                     [](const ArtworkKey& a, const ArtworkKey& b) { return a.atMs < b.atMs; });
    return timeline;
}

ArtworkPose ArtworkPoseAt(const ArtworkTimeline& timeline, double ms) {
    return timeline.empty() ? ArtworkPose{} : Along(WithReturn(timeline), ms);
}

ArtworkTimeline ArtworkFrames(const ArtworkTimeline& timeline, double lateMs) {
    if (timeline.empty()) return {{kArtworkReturnMs, ArtworkPose{}, kSettle}};
    const ArtworkTimeline keys = WithReturn(timeline);
    // Joined at the next pose when it comes sooner: a script gives its beats again every few seconds, and the one under
    // way at that moment would otherwise be cut short.
    const auto coming =
        std::find_if(keys.begin(), keys.end(), [lateMs](const ArtworkKey& key) { return key.atMs >= lateMs + kFrameMs; });
    const double joined = coming == keys.end() ? lateMs + kArtworkBlendMs : std::min(coming->atMs, lateMs + kArtworkBlendMs);
    ArtworkTimeline frames;
    auto next = std::find_if(keys.begin(), keys.end(), [joined](const ArtworkKey& key) { return key.atMs > joined; });
    if (next != keys.begin()) {
        frames.push_back({joined - lateMs, Along(keys, joined), kLinear});
        // Joined midway, the rest of a curve is no longer that curve: short straight steps follow it.
        const bool curved = next != keys.end() && next->easing != kLinear;
        for (double at = joined + kStepMs; curved && at < next->atMs - kApartMs; at += kStepMs) {
            frames.push_back({at - lateMs, Along(keys, at), kLinear});
        }
        if (next != keys.end()) {
            frames.push_back({next->atMs - lateMs, next->pose, kLinear});
            ++next;
        }
    }
    for (; next != keys.end(); ++next) frames.push_back({next->atMs - lateMs, next->pose, next->easing});
    for (std::size_t i = 1; i < frames.size(); i++) {
        frames[i].atMs = std::max(frames[i].atMs, frames[i - 1].atMs + kApartMs);
    }
    return frames;
}

bool ArtworkMotion::Play(const std::string& elementId, ArtworkTimeline timeline) {
    std::lock_guard<std::mutex> guard(m_lock);
    Give(elementId, std::move(timeline));
    return !m_listeners.empty();
}

void ArtworkMotion::Rest(const std::string& elementId) {
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_order.elementId == elementId && !m_order.timeline.empty()) Give(elementId, {});
}

void ArtworkMotion::Give(const std::string& elementId, ArtworkTimeline timeline) {
    m_order = {m_order.serial + 1, elementId, std::move(timeline), std::chrono::steady_clock::now()};
    for (const auto& [listener, wake] : m_listeners) wake();
}

ArtworkMotion::Order ArtworkMotion::Current() const {
    std::lock_guard<std::mutex> guard(m_lock);
    return m_order;
}

int ArtworkMotion::Listen(std::function<void()> wake) {
    std::lock_guard<std::mutex> guard(m_lock);
    m_listeners.emplace(m_next, std::move(wake));
    return m_next++;
}

void ArtworkMotion::Unlisten(int listener) {
    std::lock_guard<std::mutex> guard(m_lock);
    m_listeners.erase(listener);
}

ArtworkMotion& ProcessArtworkMotion() {
    static auto* motion = new ArtworkMotion();  // never destroyed: an interface thread may end after main
    return *motion;
}

}  // namespace ampify::theme
