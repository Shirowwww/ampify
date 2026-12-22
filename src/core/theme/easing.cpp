#include "easing.hpp"

namespace ampify::theme {

namespace {

struct NamedEasing {
    std::string_view name;
    EasingCurve curve;
};
constexpr std::array<NamedEasing, 5> kEasings{{
    {"linear", {0, 0, 1, 1}},
    {"ease", {0.25, 0.1, 0.25, 1}},
    {"ease-in", {0.42, 0, 1, 1}},
    {"ease-out", {0, 0, 0.58, 1}},
    {"ease-in-out", {0.42, 0, 0.58, 1}},
}};

}  // namespace

std::optional<EasingCurve> NamedCurve(std::string_view name) {
    for (const NamedEasing& easing : kEasings) {
        if (easing.name == name) return easing.curve;
    }
    return std::nullopt;
}

// t is found from x by halving, close enough for a screen.
double EaseAt(const EasingCurve& curve, double x) {
    auto at = [](double a, double b, double t) { return 3 * a * t * (1 - t) * (1 - t) + 3 * b * t * t * (1 - t) + t * t * t; };
    double low = 0, high = 1, t = x;
    for (int i = 0; i < 40; i++) {
        t = (low + high) / 2;
        (at(curve[0], curve[2], t) < x ? low : high) = t;
    }
    return at(curve[1], curve[3], t);
}

}  // namespace ampify::theme
