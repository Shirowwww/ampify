#include "quality_line.hpp"

namespace ampify {

namespace {

constexpr std::string_view kRate = "%1$S";
constexpr std::string_view kBits = "%2$S";

// What `shown` has in the place of the rate, when the rest is the short form's.
std::string_view RateOf(std::string_view shown, std::string_view shortForm) {
    const size_t at = shortForm.find(kRate);
    if (at == std::string_view::npos) return {};
    const std::string_view before = shortForm.substr(0, at);
    const std::string_view after = shortForm.substr(at + kRate.size());
    if (shown.size() <= before.size() + after.size() || !shown.starts_with(before) || !shown.ends_with(after)) return {};
    const std::string_view rate = shown.substr(before.size(), shown.size() - before.size() - after.size());
    return rate.find_first_not_of("0123456789.,") == std::string_view::npos ? rate : std::string_view{};
}

}  // namespace

std::optional<std::string> QualityLineWithBits(std::string_view shown, std::string_view shortForm,
                                               std::string_view longForm, int bits) {
    const std::string_view rate = RateOf(shown, shortForm);
    const size_t rateAt = longForm.find(kRate);
    const size_t bitsAt = longForm.find(kBits);
    if (bits <= 0 || rate.empty() || rateAt == std::string_view::npos || bitsAt == std::string_view::npos) {
        return std::nullopt;
    }
    std::string line(longForm);
    // The later one first: the other's place then still holds.
    const auto fill = [&](size_t at, std::string_view mark, std::string_view value) { line.replace(at, mark.size(), value); };
    const std::string number = std::to_string(bits);
    if (rateAt > bitsAt) {
        fill(rateAt, kRate, rate);
        fill(bitsAt, kBits, number);
    } else {
        fill(bitsAt, kBits, number);
        fill(rateAt, kRate, rate);
    }
    return line;
}

}  // namespace ampify
