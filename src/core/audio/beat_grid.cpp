#include "beat_grid.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace ampify::audio {

namespace {

constexpr std::size_t kMaxTimes = 20000;  // over an hour at 300 BPM
constexpr double kClosestMs = 100;        // two beats nearer than this are one
constexpr double kLongestBeatMs = 2500;   // a wider gap is a stretch without a beat
constexpr double kSameTimeMs = 40;        // a bar starts on the beat this close to it
constexpr std::size_t kTempoBeats = 4;    // on each side, for the tempo around a beat

constexpr double kNearMs = 150;   // a hit further than this from its beat is not on it
constexpr double kAgreeMs = 30;   // hits this close to the middle one agree with it
constexpr std::size_t kHits = 16;
constexpr std::size_t kEnoughHits = 8;
constexpr double kEnoughAgree = 0.6;

std::vector<double> Times(const Json& attributes, std::string_view name) {
    std::vector<double> times;
    const Json* list = attributes.Find(name);
    const Json::Array* items = list ? list->AsArray() : nullptr;
    if (!items) return times;
    for (const Json& item : *items) {
        const double* ms = item.AsNumber();
        if (!ms || !std::isfinite(*ms) || *ms < 0) continue;
        if (!times.empty() && *ms < times.back() + kClosestMs) continue;
        times.push_back(*ms);
        if (times.size() == kMaxTimes) break;
    }
    return times;
}

// The last of `times` at or before `at`.
std::optional<std::size_t> Before(const std::vector<double>& times, double at) {
    const auto after = std::upper_bound(times.begin(), times.end(), at);
    if (after == times.begin()) return std::nullopt;
    return static_cast<std::size_t>(after - times.begin()) - 1;
}

// The mean over a few beats, since Apple rounds each to a millisecond; a stretch without beats ends it.
double TempoAround(const std::vector<double>& beats, std::size_t beat) {
    std::size_t first = beat;
    std::size_t last = beat + 1;
    while (first > 0 && beat - first < kTempoBeats && beats[first] - beats[first - 1] <= kLongestBeatMs) first--;
    while (last + 1 < beats.size() && last - beat < kTempoBeats && beats[last + 1] - beats[last] <= kLongestBeatMs) {
        last++;
    }
    return 60000.0 * static_cast<double>(last - first) / (beats[last] - beats[first]);
}

}  // namespace

bool BeatGrid::OpensBar(std::size_t beat) const {
    if (beat >= beats.size()) return false;
    const std::optional<std::size_t> bar = Before(bars, beats[beat] + kSameTimeMs);
    return bar && std::abs(bars[*bar] - beats[beat]) <= kSameTimeMs;
}

BeatGrid GridFromAnalysis(const Json& attributes) {
    BeatGrid grid;
    const Json* beats = attributes.Find("beats");
    if (!beats) return grid;
    grid.beats = Times(*beats, "beatsInMilliseconds");
    grid.bars = Times(*beats, "barsInMilliseconds");
    if (grid.beats.size() < 2) return {};
    return grid;
}

std::optional<BeatPlace> PlaceAt(const BeatGrid& grid, double positionMs) {
    if (!std::isfinite(positionMs)) return std::nullopt;
    const std::optional<std::size_t> beat = Before(grid.beats, positionMs);
    if (!beat || *beat + 1 >= grid.beats.size()) return std::nullopt;
    const double from = grid.beats[*beat];
    const double length = grid.beats[*beat + 1] - from;
    if (length > kLongestBeatMs) return std::nullopt;

    BeatPlace place;
    place.beat = *beat;
    place.phase = (positionMs - from) / length;
    place.bpm = TempoAround(grid.beats, *beat);
    // From the beat, not the position: a bar a few ms after its first beat has begun with it.
    const std::optional<std::size_t> bar = Before(grid.bars, from + kSameTimeMs);
    if (!bar || *bar + 1 >= grid.bars.size()) return place;
    const double start = grid.bars[*bar];
    const double barLength = grid.bars[*bar + 1] - start;
    place.barPhase = std::clamp((positionMs - start) / barLength, 0.0, 1.0);
    const auto first = std::lower_bound(grid.beats.begin(), grid.beats.end(), start - kSameTimeMs);
    place.beatInBar = static_cast<int>(*beat - static_cast<std::size_t>(first - grid.beats.begin())) + 1;
    return place;
}

void GridOffset::Hear(const BeatGrid& grid, double positionMs) {
    if (!std::isfinite(positionMs)) return;
    const auto after = std::lower_bound(grid.beats.begin(), grid.beats.end(), positionMs);
    double apart = kNearMs + 1;
    if (after != grid.beats.end()) apart = positionMs - *after;
    if (after != grid.beats.begin()) {
        const double past = positionMs - *(after - 1);
        if (past < std::abs(apart)) apart = past;
    }
    if (std::abs(apart) > kNearMs) return;
    m_apart.push_back(apart);
    if (m_apart.size() > kHits) m_apart.pop_front();
    if (m_apart.size() < kEnoughHits) return;

    std::vector<double> sorted(m_apart.begin(), m_apart.end());
    std::sort(sorted.begin(), sorted.end());
    const double middle = sorted[sorted.size() / 2];
    const auto agree = std::count_if(sorted.begin(), sorted.end(),
                                     [middle](double ms) { return std::abs(ms - middle) <= kAgreeMs; });
    m_settled = static_cast<double>(agree) >= kEnoughAgree * static_cast<double>(sorted.size());
    if (m_settled) m_ms = middle;
}

void GridOffset::Restart() {
    m_apart.clear();
    m_settled = false;
}

}  // namespace ampify::audio
