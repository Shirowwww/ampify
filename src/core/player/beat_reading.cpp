#include "beat_reading.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ampify {

namespace {

constexpr double kAheadMs = 4000;  // two bars at 120 BPM: enough for a script that looks once a bar
constexpr double kSongConfidence = 0.9;      // the grid, before the sound told how late it is heard
constexpr double kBestSoundConfidence = 0.6;  // the bass falls between beats too
constexpr double kSureBeats = 2;   // without a hit for this long, the sound's beat starts to doubt
constexpr double kLostBeats = 8;   // and here it is gone
constexpr float kBarForce = 1.0f;
constexpr float kBeatForce = 0.7f;
constexpr std::uint32_t kSongHit = 0x80000000u;  // apart from the counts of the live hits

// The position heard now, on the grid's own times.
double GridPosition(const audio::GridOffset& offset, const NowPlaying& now, std::int64_t nowMs) {
    return static_cast<double>(now.PositionAt(nowMs)) - offset.Ms();
}

double SpeedOf(const NowPlaying& now) { return now.rate > 0 ? now.rate : 1; }

Json Rounded(double value, double steps) {
    return std::isfinite(value) ? Json(std::round(value * steps) / steps) : Json();
}

}  // namespace

std::optional<BeatReading> BeatFromSong(const audio::BeatGrid& grid, const audio::GridOffset& offset,
                                        const NowPlaying& now, std::int64_t nowMs) {
    const double at = GridPosition(offset, now, nowMs);
    const std::optional<audio::BeatPlace> place = audio::PlaceAt(grid, at);
    if (!place) return std::nullopt;
    const double speed = SpeedOf(now);
    BeatReading reading;
    reading.source = BeatReading::Source::Song;
    reading.playing = now.moving;
    reading.positionMs = now.PositionAt(nowMs);
    reading.bpm = place->bpm * speed;
    reading.phase = place->phase;
    reading.confidence = offset.Settled() ? 1.0 : kSongConfidence;
    reading.barPhase = place->barPhase;
    reading.beatInBar = place->beatInBar;
    if (!now.moving) return reading;
    for (std::size_t i = place->beat; i < grid.beats.size(); i++) {
        const double inMs = (grid.beats[i] - at) / speed;
        if (inMs > kAheadMs) break;
        reading.beats.push_back({inMs, grid.OpensBar(i)});
    }
    return reading;
}

BeatReading BeatFromSound(const audio::BeatHit& hit, double bpm, double tempoConfidence, const NowPlaying& now,
                          std::int64_t nowMs) {
    BeatReading reading;
    reading.playing = now.moving;
    reading.positionMs = now.PositionAt(nowMs);
    if (!now.moving || !(bpm > 0) || hit.count == 0) return reading;
    const double length = 60000.0 / bpm;
    const double beats = static_cast<double>(nowMs - hit.atMs) / length;
    if (beats < -1 || beats >= kLostBeats) return reading;
    const double doubt = std::clamp((kLostBeats - beats) / (kLostBeats - kSureBeats), 0.0, 1.0);
    reading.source = BeatReading::Source::Sound;
    reading.bpm = bpm;
    reading.phase = beats - std::floor(beats);
    reading.confidence = kBestSoundConfidence * std::clamp(tempoConfidence, 0.0, 1.0) * doubt;
    for (double inMs = -reading.phase * length; inMs <= kAheadMs; inMs += length) reading.beats.push_back({inMs, false});
    return reading;
}

std::optional<audio::BeatHit> HitFromSong(const audio::BeatGrid& grid, const audio::GridOffset& offset,
                                          const NowPlaying& now, std::int64_t nowMs) {
    const double at = GridPosition(offset, now, nowMs);
    const std::optional<audio::BeatPlace> place = audio::PlaceAt(grid, at);
    if (!place) return std::nullopt;
    audio::BeatHit hit;
    hit.count = kSongHit | static_cast<std::uint32_t>(place->beat);
    hit.force = grid.bars.empty() || grid.OpensBar(place->beat) ? kBarForce : kBeatForce;
    hit.atMs = nowMs - static_cast<std::int64_t>((at - grid.beats[place->beat]) / SpeedOf(now));
    return hit;
}

BeatWanted BeatWantedFrom(std::string_view source) {
    if (source == "song") return BeatWanted::Song;
    return source == "sound" ? BeatWanted::Sound : BeatWanted::Best;
}

Json BeatJson(const BeatReading& reading) {
    static constexpr const char* kSources[] = {"none", "sound", "song"};
    constexpr double kTenths = 10;
    constexpr double kThousandths = 1000;
    Json::Array beats;
    for (const BeatReading::Beat& beat : reading.beats) {
        beats.push_back(Json(Json::Object{{"at", Rounded(beat.inMs, kTenths)}, {"bar", Json(beat.bar)}}));
    }
    return Json(Json::Object{
        {"source", Json(kSources[static_cast<std::size_t>(reading.source)])},
        {"playing", Json(reading.playing)},
        {"positionMs", Json(static_cast<double>(reading.positionMs))},
        {"bpm", reading.bpm > 0 ? Rounded(reading.bpm, kTenths) : Json()},
        {"phase", Rounded(reading.phase, kThousandths)},
        {"confidence", Rounded(reading.confidence, kThousandths)},
        {"barPhase", reading.barPhase ? Rounded(*reading.barPhase, kThousandths) : Json()},
        {"beat", reading.beatInBar > 0 ? Json(static_cast<double>(reading.beatInBar)) : Json()},
        {"beats", Json(std::move(beats))},
    });
}

}  // namespace ampify
