#pragma once

// When a looping video goes back to its start: a moment before its end. A Windows player that reaches the end and
// starts again keeps about 2 MB of video memory each time, until it is closed (src/win/artwork/video_rewind.hpp).

#include <algorithm>
#include <chrono>

namespace ampify::ui {

inline constexpr std::chrono::milliseconds kRewindBefore{100};   // before the end: about three pictures
inline constexpr std::chrono::milliseconds kShortestLoop{1000};  // a shorter one would lose too much of itself
inline constexpr std::chrono::milliseconds kSoonestCheck{10};
inline constexpr std::chrono::milliseconds kLatestCheck{1000};
inline constexpr std::chrono::milliseconds kLongestTail{1000};   // more than any stream seen (0.3 s)

struct RewindCheck {
    bool rewind = false;
    std::chrono::milliseconds next = kLatestCheck;  // until the next look at the video
    bool operator==(const RewindCheck&) const = default;
};

// `duration` is 0 while the video is not open yet.
constexpr RewindCheck CheckRewind(std::chrono::milliseconds duration, std::chrono::milliseconds position) noexcept {
    if (duration < kShortestLoop) return {};
    const std::chrono::milliseconds left = duration - position - kRewindBefore;
    if (left <= std::chrono::milliseconds::zero()) return {true, kLatestCheck};
    return {false, std::clamp(left, kSoonestCheck, kLatestCheck)};
}

// Some streams end a little before the duration they announce, and start again by themselves before our rewind. A video
// seen at `before`, then at `position` after `elapsed` of play: where it really ended, or `duration` when it did not
// start again meanwhile.
constexpr std::chrono::milliseconds RealEnd(std::chrono::milliseconds duration, std::chrono::milliseconds before,
                                            std::chrono::milliseconds elapsed,
                                            std::chrono::milliseconds position) noexcept {
    if (position >= before) return duration;
    const std::chrono::milliseconds end = before + elapsed - position;
    return end < duration && duration - end <= kLongestTail ? end : duration;
}

}  // namespace ampify::ui
