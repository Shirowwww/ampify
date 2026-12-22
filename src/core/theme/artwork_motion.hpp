#pragma once

// The move a theme's script gives its artwork layers (Ampify.artwork, src/core/natives/artwork.cpp): poses with their
// times, handed over ahead of time and played by the compositor (src/win/theme/artwork_mover.*). The script wakes up once
// a bar, not at each frame, and the layers go back to rest by themselves when it stops.

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../base/json.hpp"
#include "easing.hpp"

namespace ampify::theme {

struct ArtworkPose {
    double scale = 1;
    double x = 0;  // pixels
    double y = 0;
    double rotate = 0;  // degrees
    bool operator==(const ArtworkPose&) const = default;
};

struct ArtworkKey {
    double atMs = 0;  // from the moment the script handed it over; negative for one already passed
    ArtworkPose pose;
    EasingCurve easing{0, 0, 1, 1};  // of the way from the key before
    bool operator==(const ArtworkKey&) const = default;
};

using ArtworkTimeline = std::vector<ArtworkKey>;  // by time; empty: rest

inline constexpr double kArtworkBlendMs = 80;    // from the pose on screen into a new timeline
inline constexpr double kArtworkReturnMs = 600;  // from the last key back to rest

// The keyframes of a script, [{at, scale, x, y, rotate, easing}], clamped to what a layer may do and sorted. Nothing,
// with the reason in `problem`, for a value that is not a number, an unknown easing, or too many keys.
std::optional<ArtworkTimeline> ReadArtworkTimeline(const Json& keyframes, std::string& problem);

// The pose at `ms`: the first one before the first key, then on its way back to rest after the last.
ArtworkPose ArtworkPoseAt(const ArtworkTimeline& timeline, double ms);

// What the compositor still has to play `lateMs` after the hand-over, its times from now on: from wherever the layer
// stands, over kArtworkBlendMs into the timeline, along it, and back to rest.
ArtworkTimeline ArtworkFrames(const ArtworkTimeline& timeline, double lateMs);

struct ArtworkMotionHost {
    static constexpr std::string_view kCapabilityName = "artwork.motion";
    virtual ~ArtworkMotionHost() = default;
    // False when no artwork layer is there to move.
    virtual bool Play(const std::string& elementId, ArtworkTimeline timeline) = 0;
    // Back to rest, unless another element has the layers since.
    virtual void Rest(const std::string& elementId) = 0;
};

// Between the scripts' thread and the interface threads (the main window's, the mini player's). Any thread.
class ArtworkMotion final : public ArtworkMotionHost {
public:
    struct Order {
        std::uint64_t serial = 0;  // moves with each order; 0 before the first
        std::string elementId;
        ArtworkTimeline timeline;
        std::chrono::steady_clock::time_point at;
    };

    bool Play(const std::string& elementId, ArtworkTimeline timeline) override;
    void Rest(const std::string& elementId) override;
    Order Current() const;

    // `wake` runs on the thread that gives an order, under the lock: it only posts to its own thread. Kept while its
    // owner has a layer to move, so nothing listens otherwise.
    int Listen(std::function<void()> wake);
    void Unlisten(int listener);

private:
    void Give(const std::string& elementId, ArtworkTimeline timeline);

    mutable std::mutex m_lock;
    Order m_order;
    std::map<int, std::function<void()>> m_listeners;
    int m_next = 1;
};

// The one of this process.
ArtworkMotion& ProcessArtworkMotion();

}  // namespace ampify::theme
