#pragma once

// The easings of CSS: their names, and where a curve stands at a share of its time.

#include <array>
#include <optional>
#include <string_view>

namespace ampify::theme {

using EasingCurve = std::array<double, 4>;  // cubic-bezier(x1, y1, x2, y2)

// linear, ease, ease-in, ease-out or ease-in-out; nothing for another word.
std::optional<EasingCurve> NamedCurve(std::string_view name);

// y of the curve at x, from 0 to 1.
double EaseAt(const EasingCurve& curve, double x);

}  // namespace ampify::theme
