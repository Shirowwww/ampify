#include "curve.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::automix {

double CurveAt(const Curve& curve, double at, double none) {
    if (curve.empty()) return none;
    if (at <= curve.front().at) return curve.front().value;
    auto next = std::upper_bound(curve.begin(), curve.end(), at, [](double t, const CurvePoint& p) { return t < p.at; });
    if (next == curve.end()) return curve.back().value;
    const CurvePoint& from = *(next - 1);
    const double x = (at - from.at) / (next->at - from.at);
    const double y = from.power > 0 ? std::pow(x, from.power) : 1 - std::pow(1 - x, -from.power);
    return from.value + (next->value - from.value) * y;
}

bool CurveFits(const Curve& curve, double from, double to, double least, double most) {
    if (curve.size() > kMaxCurvePoints) return false;
    for (size_t i = 0; i < curve.size(); i++) {
        const CurvePoint& p = curve[i];
        if (!(p.at >= from && p.at <= to) || (i > 0 && !(p.at > curve[i - 1].at))) return false;
        if (!(p.value >= least && p.value <= most)) return false;
        if (!(std::abs(p.power) >= 0.1 && std::abs(p.power) <= 10)) return false;
    }
    return true;
}

bool ReadCurve(const Json& json, Curve& into) {
    const Json::Array* points = json.AsArray();
    if (!points || points->empty() || points->size() > kMaxCurvePoints) return false;
    Curve curve;
    for (const Json& point : *points) {
        const Json::Array* numbers = point.AsArray();
        if (!numbers || numbers->size() < 2 || numbers->size() > 3) return false;
        if (!std::all_of(numbers->begin(), numbers->end(), [](const Json& n) { return n.AsNumber() != nullptr; })) return false;
        curve.push_back({*(*numbers)[0].AsNumber(), *(*numbers)[1].AsNumber(), numbers->size() == 3 ? *(*numbers)[2].AsNumber() : 1});
    }
    into = std::move(curve);
    return true;
}

}  // namespace ampify::automix
