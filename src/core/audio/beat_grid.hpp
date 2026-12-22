#pragma once

// The beats of a song as Apple's analysis gives them (beatsInMilliseconds, barsInMilliseconds: apple_web.hpp), and
// where a playback position falls among them. Portable: the tests drive it with plain numbers.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "../base/json.hpp"

namespace ampify::audio {

struct BeatGrid {
    std::vector<double> beats;  // in ms from the start of the song, ascending
    std::vector<double> bars;   // where each bar starts; may be empty

    bool OpensBar(std::size_t beat) const;
};

// The grid of Apple's attributes for one song. Without beats when Apple gives none, or none that reads.
BeatGrid GridFromAnalysis(const Json& attributes);

struct BeatPlace {
    std::size_t beat = 0;   // the last beat passed, an index of BeatGrid::beats
    double phase = 0;       // 0 on that beat, towards 1 at the next
    double bpm = 0;         // around there, so a song that changes tempo is followed
    std::optional<double> barPhase;  // the same over the bar
    int beatInBar = 0;               // from 1; 0 without bars
};

// Nothing before the first beat, after the last, or in a stretch without beats.
std::optional<BeatPlace> PlaceAt(const BeatGrid& grid, double positionMs);

// How far after Apple's position its beats are heard. The player's position runs ahead of the sound by what the
// output holds, which differs between outputs: the live bass hits (bass_hits.hpp) that fall near a beat measure it.
class GridOffset {
public:
    // A hit of the bass at this position of the song. One far from any beat says nothing.
    void Hear(const BeatGrid& grid, double positionMs);
    // Another song: its own hits must agree again. The offset stays, since the output is likely the same.
    void Restart();
    double Ms() const { return m_ms; }  // 0 until measured
    bool Settled() const { return m_settled; }

private:
    std::deque<double> m_apart;
    double m_ms = 0;
    bool m_settled = false;
};

}  // namespace ampify::audio
