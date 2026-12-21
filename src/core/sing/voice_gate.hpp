#pragma once

// Sing's light mode only while someone sings. The light filter takes the centre of the stereo image away, and between
// the sung lines that centre is the music (a lead guitar, a pad, the snare's body): turning it down there hollows the
// song for nothing. Apple's own analysis of a song says where its voice is (vocalActivity, tenths of a second, with a
// strength), so the removal opens a little before each sung span and holds a little after it, and the song plays as
// recorded in between. Without that analysis (a song outside the catalog, no network, Apple never analysed it, or no
// span sung at all) the removal stays on everywhere, as before.
//
// Portable: the spans come from Apple's attributes as Ampify.music.analysis gives them; src/win/audio/sing.cpp
// fetches them in the audio process and reads Apple's time for the song there.

#include <cstddef>
#include <vector>

namespace ampify {
class Json;
}

namespace ampify::sing {

// The removal starts coming in this long before a sung span starts...
inline constexpr double kOpenBefore = 0.3;
// ...and stays on this long after it ends, so that it does not come and go between two lines.
inline constexpr double kHoldAfter = 1.1;
// How long the removal takes to come in, and to go: slow enough to be heard as nothing.
inline constexpr double kGateAttack = 0.25;
inline constexpr double kGateRelease = 0.6;

struct SungSpan {
    double from = 0;  // seconds of the song
    double to = 0;
};

// The spans of `attributes` (one song of Apple's analysis) that are sung, `low` strength or more, widened by
// kOpenBefore and kHoldAfter and merged, in order. Empty when there are none or the attributes are not that shape.
std::vector<SungSpan> SungSpans(const Json& attributes);

// Whether `seconds` of the song is inside one of `spans` (as SungSpans gives them).
bool SungAt(const std::vector<SungSpan>& spans, double seconds);

// How much of the removal applies, 0 to 1, moving in a straight line toward 1 while sung and toward 0 otherwise.
// One audio thread.
class GateRamp {
public:
    // The depth for the block that follows, `frames` at `rate` later.
    double Step(bool sung, size_t frames, int rate);
    void Reset(double depth) { m_depth = depth; }
    double Depth() const { return m_depth; }

private:
    double m_depth = 1;
};

// The voice to give the light filter for Sing's voice `voice` (0..1, what stays of it) at gate depth `depth`: all of
// the voice at depth 0, `voice` at depth 1.
inline double GatedVoice(double voice, double depth) { return 1 - depth * (1 - voice); }

}  // namespace ampify::sing
