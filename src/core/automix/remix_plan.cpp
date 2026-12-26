#include "remix_plan.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace ampify::automix {

namespace {

constexpr double kMinTempo = 20;
constexpr double kMaxTempo = 300;
constexpr double kMinFilterHz = 10;
constexpr double kMaxFilterHz = 20000;
constexpr size_t kMaxFilters = 2;
constexpr double kMinPieceBeats = 1.0 / 16;
constexpr double kMaxPieceBeats = 8;
constexpr double kMaxDelayBeats = 4;
constexpr double kMaxSwingBeats = 64;
constexpr double kMaxFeedback = 0.9;
constexpr double kMaxReverbSeconds = 60;
constexpr double kMaxLevel = 1;

bool Within(double value, double least, double most) { return value >= least && value <= most; }

// The fields named, all required, all numbers.
bool ReadNumbers(const Json& object, std::initializer_list<std::pair<const char*, double*>> fields) {
    if (!object.IsObject()) return false;
    for (const auto& [name, into] : fields) {
        const Json* value = object.Find(name);
        if (!value || !value->AsNumber()) return false;
        *into = *value->AsNumber();
    }
    return true;
}

bool ReadCurveOf(const Json& object, const char* name, Curve& into) {
    const Json* curve = object.Find(name);
    return curve && ReadCurve(*curve, into);
}

bool ReadFilter(const Json& json, RemixSong::Filter& into) {
    if (!ReadNumbers(json, {{"from", &into.from}}) || !ReadCurveOf(json, "hertz", into.hertz)) return false;
    const Json* type = json.Find("type");
    if (!type || !type->AsString() || (*type->AsString() != "high" && *type->AsString() != "low")) return false;
    into.high = *type->AsString() == "high";
    return !json.Find("resonance") || ReadCurveOf(json, "resonance", into.resonance);
}

bool ReadRepeater(const Json& json, RemixSong::Repeater& into) {
    if (!ReadNumbers(json, {{"from", &into.from}, {"to", &into.to}})) return false;
    Curve pieces;
    if (!ReadCurveOf(json, "beats", pieces)) return false;
    for (const CurvePoint& piece : pieces) into.beats.emplace_back(piece.at, piece.value);
    return true;
}

bool ReadSong(const Json& json, RemixSong& into) {
    if (!json.IsObject()) return false;
    if (const Json* filters = json.Find("filters")) {
        const Json::Array* list = filters->AsArray();
        if (!list || list->size() > kMaxFilters) return false;
        for (const Json& filter : *list) {
            if (!ReadFilter(filter, into.filters.emplace_back())) return false;
        }
    }
    if (const Json* repeater = json.Find("repeater"); repeater && !ReadRepeater(*repeater, into.repeater.emplace())) return false;
    if (const Json* gate = json.Find("gate")) {
        RemixSong::Gate& to = into.gate.emplace();
        if (!ReadNumbers(*gate, {{"from", &to.from}, {"beats", &to.beats}}) || !ReadCurveOf(*gate, "depth", to.depth)) return false;
    }
    if (const Json* flanger = json.Find("flanger")) {
        RemixSong::Flanger& to = into.flanger.emplace();
        if (!ReadNumbers(*flanger, {{"from", &to.from}, {"beats", &to.beats}, {"feedback", &to.feedback},
                                    {"depth", &to.depth}, {"center", &to.center}}) ||
            !ReadCurveOf(*flanger, "mix", to.mix)) {
            return false;
        }
    }
    if (const Json* delay = json.Find("delay")) {
        RemixSong::Delay& to = into.delay.emplace();
        if (!ReadNumbers(*delay, {{"from", &to.from}, {"beats", &to.beats}, {"feedback", &to.feedback}}) ||
            !ReadCurveOf(*delay, "level", to.level)) {
            return false;
        }
    }
    if (const Json* reverb = json.Find("reverb")) {
        RemixSong::Reverb& to = into.reverb.emplace();
        if (!ReadNumbers(*reverb, {{"from", &to.from}, {"seconds", &to.seconds}, {"level", &to.level}}) ||
            !ReadCurveOf(*reverb, "send", to.send)) {
            return false;
        }
    }
    return true;
}

std::string CheckSong(const RemixSong& song, double first, double last) {
    auto within = [&](double at) { return at >= first && at <= last; };
    auto unit = [&](const Curve& curve) { return CurveFits(curve, first, last, 0, kMaxLevel); };
    for (const RemixSong::Filter& filter : song.filters) {
        if (!within(filter.from) || filter.hertz.empty() || !CurveFits(filter.hertz, first, last, kMinFilterHz, kMaxFilterHz) ||
            !unit(filter.resonance)) {
            return "a filter of the remix does not fit the mix";
        }
    }
    if (song.filters.size() > kMaxFilters) return "the remix has more than two filters";
    if (song.repeater) {
        const RemixSong::Repeater& repeater = *song.repeater;
        if (!within(repeater.from) || !(repeater.to > repeater.from && repeater.to <= last) || repeater.beats.empty()) {
            return "the remix's repeater does not fit the mix";
        }
        for (size_t i = 0; i < repeater.beats.size(); i++) {
            const auto& [at, beats] = repeater.beats[i];
            if (!within(at) || (i > 0 && !(at > repeater.beats[i - 1].first))) return "the remix's repeater does not fit the mix";
            if (!Within(beats, kMinPieceBeats, kMaxPieceBeats)) return "a repeated piece must be 1/16 to 8 beats long";
        }
    }
    if (song.gate && (!within(song.gate->from) || !Within(song.gate->beats, kMinPieceBeats, kMaxSwingBeats) || !unit(song.gate->depth))) {
        return "the remix's gate does not fit the mix";
    }
    if (song.flanger) {
        const RemixSong::Flanger& flanger = *song.flanger;
        if (!within(flanger.from) || !Within(flanger.beats, kMinPieceBeats, kMaxSwingBeats) || !unit(flanger.mix) ||
            !Within(flanger.feedback, 0, kMaxFeedback) || !Within(flanger.depth, 0, 1) || !Within(flanger.center, 0, 1)) {
            return "the remix's flanger does not fit the mix";
        }
    }
    if (song.delay) {
        const RemixSong::Delay& delay = *song.delay;
        if (!within(delay.from) || !Within(delay.beats, kMinPieceBeats, kMaxDelayBeats) || !unit(delay.level) ||
            !Within(delay.feedback, 0, kMaxFeedback)) {
            return "the remix's delay does not fit the mix";
        }
    }
    if (song.reverb) {
        const RemixSong::Reverb& reverb = *song.reverb;
        if (!within(reverb.from) || !Within(reverb.seconds, 0.05, kMaxReverbSeconds) || !unit(reverb.send) ||
            !Within(reverb.level, 0, kMaxLevel)) {
            return "the remix's reverb does not fit the mix";
        }
    }
    return {};
}

}  // namespace

RemixSettings SettingsAt(const RemixSong& song, double aTime) {
    RemixSettings now;
    for (size_t i = 0; i < std::min(song.filters.size(), now.filters.size()); i++) {
        const RemixSong::Filter& filter = song.filters[i];
        now.filters[i] = {aTime >= filter.from, filter.high, CurveAt(filter.hertz, aTime, 1000), CurveAt(filter.resonance, aTime, 0)};
    }
    if (song.repeater) {
        now.repeater.on = aTime >= song.repeater->from && aTime < song.repeater->to;
        if (!song.repeater->beats.empty()) now.repeater.beats = song.repeater->beats.front().second;
        for (const auto& [at, beats] : song.repeater->beats) {
            if (aTime >= at) now.repeater.beats = beats;
        }
    }
    if (song.gate) now.gate = {aTime >= song.gate->from, song.gate->beats, CurveAt(song.gate->depth, aTime, 0)};
    if (song.flanger) {
        now.flanger = {aTime >= song.flanger->from,  song.flanger->beats, CurveAt(song.flanger->mix, aTime, 0),
                       song.flanger->feedback, song.flanger->depth, song.flanger->center};
    }
    if (song.delay) {
        now.delay = {aTime >= song.delay->from, song.delay->beats, song.delay->feedback, CurveAt(song.delay->level, aTime, 0)};
    }
    if (song.reverb) {
        now.reverb = {aTime >= song.reverb->from, song.reverb->seconds, CurveAt(song.reverb->send, aTime, 0), song.reverb->level};
    }
    return now;
}

bool KeepsTime(const RemixSong& song) { return song.repeater || song.gate || song.flanger || song.delay; }

bool NoEffects(const RemixSong& song) { return song.filters.empty() && !song.reverb && !KeepsTime(song); }

std::string CheckRemix(const Remix& remix, double first, double last) {
    if (!Within(remix.tempo, kMinTempo, kMaxTempo)) return "the remix's tempo must be between 20 and 300 beats a minute";
    if (std::string why = CheckSong(remix.current, first, last); !why.empty()) return why;
    return CheckSong(remix.next, first, last);
}

bool ReadRemix(const Json& json, Remix& into) {
    if (!ReadNumbers(json, {{"tempo", &into.tempo}})) return false;
    const Json* current = json.Find("current");
    const Json* next = json.Find("next");
    return (!current || ReadSong(*current, into.current)) && (!next || ReadSong(*next, into.next));
}

}  // namespace ampify::automix
