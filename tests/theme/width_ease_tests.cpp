#include <chrono>
#include <limits>

#include "../../src/core/theme/width_ease.hpp"
#include "../test.hpp"

using ampify::theme::WidthEase;

namespace {

constexpr double kRoom = 400, kCapMs = 1200, kStep = 0.5;

WidthEase::Time At(int ms) { return WidthEase::Time(std::chrono::hours(1)) + std::chrono::milliseconds(ms); }

// A progress line on its way from 100 to 102, half a second into the second between two writes.
WidthEase MovingLine() {
    WidthEase ease;
    ease.Written(100, kRoom, kCapMs, At(0));
    ease.Written(102, kRoom, kCapMs, At(1000));
    ease.Frame(At(1500), kStep);
    return ease;
}

}  // namespace

TEST_CASE(WidthEase_ReachesTheNextWidthInTheTimeItTookToCome) {
    WidthEase ease;
    CHECK(ease.Written(100, kRoom, kCapMs, At(0)) == 100.0);
    CHECK(ease.Written(102, kRoom, kCapMs, At(1000)) == 100.0);
    CHECK(ease.Frame(At(1500), kStep) == 101.0);
    CHECK(!ease.Frame(At(1510), kStep));  // too little to draw
    CHECK(ease.Frame(At(2000), kStep) == 102.0);
    CHECK(!ease.Moving());
    CHECK(ease.Written(10, kRoom, kCapMs, At(3000)) == 10.0);  // a new song: no glide back
    CHECK(!ease.Moving());
}

TEST_CASE(WidthEase_LetsGoOfALineWhoseWidthAppleTakesAway) {
    WidthEase ease = MovingLine();
    CHECK(!ease.Written(std::numeric_limits<double>::quiet_NaN(), kRoom, kCapMs, At(1600)));
    CHECK(!ease.Moving());
    CHECK(!ease.Frame(At(1700), kStep));  // the old song's width does not come back over Apple's Auto
    CHECK(!ease.Apple());                 // nor when the theme goes
    CHECK(ease.Written(103, kRoom, kCapMs, At(2600)) == 103.0);  // the next width stands at once
}
