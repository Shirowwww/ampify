#pragma once

// The beat right now, for Ampify.music.beat() (src/core/natives/music.cpp): from the song's own grid and the playback
// position when Apple has one, else from the sound. The two readings are plain functions, driven by the tests.

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "../audio/beat_grid.hpp"
#include "../audio/beat_pulse.hpp"
#include "../base/json.hpp"
#include "now_playing.hpp"

namespace ampify {

struct BeatReading {
    enum class Source { None, Sound, Song };
    struct Beat {
        double inMs = 0;  // from now, in real time; negative for the beat just passed
        bool bar = false;  // it opens a bar
    };
    Source source = Source::None;
    bool playing = false;  // and heard moving
    std::int64_t positionMs = 0;
    double bpm = 0;    // as heard: Apple's player speed counts
    double phase = 0;  // 0 on the beat, towards 1 at the next
    double confidence = 0;
    std::optional<double> barPhase;
    int beatInBar = 0;         // from 1; 0 when unknown
    std::vector<Beat> beats;   // the last beat and those of the next seconds; none while nothing moves
};

// Nothing where the grid has no beat: the caller turns to the sound.
std::optional<BeatReading> BeatFromSong(const audio::BeatGrid& grid, const audio::GridOffset& offset,
                                        const NowPlaying& now, std::int64_t nowMs);
// From the newest bass hit and the tempo heard. No beat once the hits stopped for a few beats.
BeatReading BeatFromSound(const audio::BeatHit& hit, double bpm, double tempoConfidence, const NowPlaying& now,
                          std::int64_t nowMs);
// The grid's last beat as a hit of the bass, for `on-song-beat`: stronger on the first beat of a bar.
std::optional<audio::BeatHit> HitFromSong(const audio::BeatGrid& grid, const audio::GridOffset& offset,
                                          const NowPlaying& now, std::int64_t nowMs);
Json BeatJson(const BeatReading& reading);

// What a script asks for: the song's grid with the sound in its place where it has none, or one of the two alone.
enum class BeatWanted { Best, Song, Sound };
BeatWanted BeatWantedFrom(std::string_view source);  // "song", "sound"; Best for anything else

struct BeatHost {
    static constexpr std::string_view kCapabilityName = "music.beat";
    virtual ~BeatHost() = default;
    // `sound`: the caller may listen (audio.analyze). Without it, only the song's own grid answers.
    virtual BeatReading Beat(bool sound, BeatWanted wanted) = 0;
};

}  // namespace ampify
