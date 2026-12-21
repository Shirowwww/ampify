#include "voice_gate.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "../base/json.hpp"

namespace ampify::sing {

namespace {

constexpr double kMilli = 1000.0;
// Apple's strengths, weakest first. Its "very-low" spans fill the gaps between lines (breaths, reverb, a backing
// "ooh"): what is sung starts at "low".
constexpr std::string_view kStrengths[] = {"very-low", "low", "medium", "high", "very-high"};
constexpr size_t kFirstSung = 1;

bool Sung(const Json& span) {
    const Json* strength = span.Find("strength");
    const std::string* name = strength ? strength->AsString() : nullptr;
    if (!name) return false;
    const auto* found = std::find(std::begin(kStrengths), std::end(kStrengths), *name);
    return found != std::end(kStrengths) && static_cast<size_t>(found - std::begin(kStrengths)) >= kFirstSung;
}

}  // namespace

std::vector<SungSpan> SungSpans(const Json& attributes) {
    std::vector<SungSpan> spans;
    const Json* activity = attributes.Find("vocalActivity");
    const Json::Array* list = activity ? activity->AsArray() : nullptr;
    if (!list) return spans;
    for (const Json& span : *list) {
        const Json* start = span.Find("startInMilliseconds");
        const Json* end = span.Find("endInMilliseconds");
        const double* from = start ? start->AsNumber() : nullptr;
        const double* to = end ? end->AsNumber() : nullptr;
        if (!from || !to || !std::isfinite(*from) || !std::isfinite(*to) || *to <= *from || !Sung(span)) continue;
        spans.push_back({*from / kMilli - kOpenBefore, *to / kMilli + kHoldAfter});
    }
    std::sort(spans.begin(), spans.end(), [](const SungSpan& a, const SungSpan& b) { return a.from < b.from; });
    std::vector<SungSpan> merged;
    for (const SungSpan& span : spans) {
        if (!merged.empty() && span.from <= merged.back().to) {
            merged.back().to = std::max(merged.back().to, span.to);
        } else {
            merged.push_back(span);
        }
    }
    return merged;
}

bool SungAt(const std::vector<SungSpan>& spans, double seconds) {
    // The first span that ends after `seconds`: sung when it has started.
    auto it = std::upper_bound(spans.begin(), spans.end(), seconds,
                               [](double at, const SungSpan& span) { return at < span.to; });
    return it != spans.end() && it->from <= seconds;
}

double GateRamp::Step(bool sung, size_t frames, int rate) {
    if (rate <= 0) return m_depth;
    const double seconds = static_cast<double>(frames) / rate;
    m_depth = sung ? std::min(1.0, m_depth + seconds / kGateAttack) : std::max(0.0, m_depth - seconds / kGateRelease);
    return m_depth;
}

}  // namespace ampify::sing
