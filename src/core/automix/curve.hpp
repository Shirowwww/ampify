#pragma once

// A line through points in time, for what a mix's keys cannot follow. Pure C++.

#include <vector>

#include "../base/json.hpp"

namespace ampify::automix {

// From a point to the next it moves along x^power, or, with a negative power, 1 - (1 - x)^-power: 1 is straight, 0.5 an
// equal-power fade in, -0.5 the fade out it goes with. Before the first point it is at the first, after the last at the
// last.
struct CurvePoint {
    double at = 0;  // A's time
    double value = 0;
    double power = 1;
};
using Curve = std::vector<CurvePoint>;  // empty: none

inline constexpr size_t kMaxCurvePoints = 16;

// Where a curve is at A's time `at`; `none` without points.
double CurveAt(const Curve& curve, double at, double none);

// Whether its points are in time order from `from` to `to`, with values from `least` to `most`. One without points is.
bool CurveFits(const Curve& curve, double from, double to, double least, double most);

// The curve [[at, value], [at, value, power], ...]; false when it is anything else, or empty, or too long.
bool ReadCurve(const Json& json, Curve& into);

}  // namespace ampify::automix
