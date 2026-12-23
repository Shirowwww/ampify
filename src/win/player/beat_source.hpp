#pragma once

// The beat of the song playing, in the interface process: its grid from Apple's analysis, the bass hits the engine
// shares, and what the two say of each other. Behind Ampify.music.beat() and the themes' `on-song-beat`.

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "../../core/player/beat_reading.hpp"
#include "../../core/player/song_beats.hpp"

namespace ampify::win {

class BeatSource final : public BeatHost {
public:
    BeatSource();

    // Any thread. With `sound`, asks the engine for the analysis while the grid is missing or its offset not measured,
    // and at each call that wants the sound alone.
    BeatReading Beat(bool sound, BeatWanted wanted) override;

    // The grid's last beat, for `on-song-beat`; nothing without a grid there, or while AutoMix's mix is heard (the
    // position is then that of one song only): the caller shows the live hits instead. Any thread, at each frame.
    struct SongHit {
        audio::BeatHit hit;
        bool settled = false;  // the live hits have nothing more to teach
    };
    std::optional<SongHit> Hit(const audio::BeatHit& live, std::int64_t nowMs);

private:
    std::shared_ptr<const audio::BeatGrid> Follow(const NowPlaying& now, const audio::BeatHit& live, std::int64_t nowMs);

    std::mutex m_lock;
    SongBeats m_songs;
    std::string m_song;  // the catalog id m_offset listens to
    audio::GridOffset m_offset;
    std::uint32_t m_heard = 0;  // the count of the last live hit compared with the grid
};

// The one of this process. Never destroyed: a fetch may still run while the process exits.
BeatSource& InterfaceBeat();

}  // namespace ampify::win
