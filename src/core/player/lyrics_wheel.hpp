#pragma once

// Who takes the mouse wheel over the lyrics of a panel that scrolls too (the `lyrics` node, ui_renderer_playing.cpp).

#include <chrono>

namespace ampify {

inline constexpr auto kLyricsWheelPause = std::chrono::milliseconds(250);
inline constexpr double kLyricsWheelReach = 6;  // pixels: more than a hand shakes between two turns of the wheel

// The lines take the wheel as soon as the pointer is moved onto them, or after a short pause. The panel keeps it while
// it is being scrolled past them: turn after turn, under a pointer that stands still. `sinceRest` and `moved` count
// from the pointer's arrival on the lines, or from the last turn the panel took.
constexpr bool LyricsTakeWheelAfter(std::chrono::milliseconds sinceRest, double moved) {
    return sinceRest >= kLyricsWheelPause || moved >= kLyricsWheelReach;
}

}  // namespace ampify
