#pragma once

// The effects of a mix on its two songs, as a plan gives them: which are on from when, and how they move over A's time.
// remix_fx.hpp plays them. Pure C++.

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../base/json.hpp"
#include "curve.hpp"
#include "remix_fx.hpp"

namespace ampify::automix {

// The effects on one song. Each is on from `from` (A's time) to the end of the mix, the repeater until `to`.
struct RemixSong {
    struct Filter {
        double from = 0;
        bool high = false;
        Curve hertz;
        Curve resonance;  // none: 0
    };
    struct Repeater {
        double from = 0;
        double to = 0;
        std::vector<std::pair<double, double>> beats;  // from a time on, the length of the piece
    };
    struct Gate {
        double from = 0;
        double beats = 1;
        Curve depth;
    };
    struct Flanger {
        double from = 0;
        double beats = 16;
        double feedback = 0;
        double depth = 0;
        double center = 0.5;
        Curve mix;
    };
    struct Delay {
        double from = 0;
        double beats = 0.75;
        double feedback = 0;
        Curve level;
    };
    struct Reverb {
        double from = 0;
        double seconds = 1;
        double level = 1;
        Curve send;
    };
    std::vector<Filter> filters;  // two at most
    std::optional<Repeater> repeater;
    std::optional<Gate> gate;
    std::optional<Flanger> flanger;
    std::optional<Delay> delay;
    std::optional<Reverb> reverb;
};

struct Remix {
    // The current song's own beats a minute, counted from the first key. Its effects follow its speed; the next song's
    // count at MixPlan::rate times as many, the tempo it is heard at. 0: no effects.
    double tempo = 0;
    RemixSong current;
    RemixSong next;
};

constexpr double kRemixOutSeconds = 0.1;  // the effects go out in half of this after the mix

// Whether a song has effects that count beats, and whether it has none at all.
bool KeepsTime(const RemixSong& song);
bool NoEffects(const RemixSong& song);

// What the effects of a song do at A's time `aTime`.
RemixSettings SettingsAt(const RemixSong& song, double aTime);

// Why the effects do not fit a mix from `first` to `last`, or empty.
std::string CheckRemix(const Remix& remix, double first, double last);

// {tempo, current: {filters: [{from, type, hertz, resonance}], repeater: {from, to, beats: [[at, beats], ...]},
// gate: {from, beats, depth}, flanger: {from, beats, feedback, depth, center, mix}, delay: {from, beats, feedback, level},
// reverb: {from, seconds, level, send}}, next: the same}: hertz, resonance, a gate's depth, a flanger's mix, a delay's
// level and a reverb's send are curves. False when it is anything else.
bool ReadRemix(const Json& json, Remix& into);

}  // namespace ampify::automix
