#pragma once

// What plays now, shared inside one process: the extension thread reads the player every kPlayerPeriod and, in the
// process that has an interface, publishes it here (src/kernel/kernel.cpp); the interface thread draws from it (the karaoke of the `lyrics` node, src/win/ui/ui_renderer.cpp) at its own
// pace, moving the position on between two reads. Any thread.

#include <cstdint>
#include <memory>
#include <string>

#include "lyrics.hpp"
#include "player_state.hpp"

namespace ampify {

struct NowPlaying {
    std::string trackKey;  // TrackKey of the snapshot
    std::string title;     // the song's, as Apple shows it; the library album panel finds it by them
    std::string album;
    std::string catalogId;  // empty for a song outside the catalog
    bool playing = false;
    bool moving = false;  // playing and heard moving: false while the song loads or its stream stalls
    int64_t positionMs = 0;
    int64_t atMs = 0;                      // steady clock, in ms, when positionMs was read
    double rate = 1;                       // Apple's player speed
    std::shared_ptr<const Lyrics> lyrics;  // of trackKey, null until Apple has them

    // The position at `nowMs` on the same clock as atMs: it moves on at the player's speed while the song is heard
    // moving.
    int64_t PositionAt(int64_t nowMs) const { return ExtrapolatePosition(positionMs, atMs, nowMs, moving, rate); }
};

void PublishNowPlaying(NowPlaying now);
NowPlaying CurrentNowPlaying();

}  // namespace ampify
