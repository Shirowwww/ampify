#pragma once

// Apple's animated covers are fragmented MP4 files whose first picture is at 10 seconds, as its streaming tools write
// them. Played as a file, Windows shows nothing for those ten seconds, at the start and again at each loop.

#include <cstdint>
#include <span>

namespace ampify {

// Moves each track of a fragmented MP4 file so that its first fragment starts at 0. In place; true when a time was
// changed. A file that is cut short or not of that kind is left alone from where it stops making sense.
bool StartVideoAtZero(std::span<std::uint8_t> file);

}  // namespace ampify
