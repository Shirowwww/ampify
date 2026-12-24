// Apple's sound effects, put back on a track that lost them.

#include "../../src/core/automix/effect_tracks.hpp"
#include "../test.hpp"

using ampify::automix::EffectSetup;
using ampify::automix::EffectTracks;

namespace {
const int kTap = 0;
}

TEST_CASE(EffectTracks_ATrackPreparedTwiceAndTakenBackOnceGetsItsEffectsBackOnce) {
    // As journalled on a skip with the Sound Enhancer on (24/12/2026, issue #5).
    EffectTracks tracks;
    tracks.Prepared(&kTap, 2, {4096, {}});
    tracks.Prepared(&kTap, 2, {4096, {}});
    tracks.Unprepared(&kTap, 2);
    const auto lost = tracks.TakeLost(&kTap, 2);
    REQUIRE(lost.has_value());
    CHECK(lost->maxFrames == 4096);
    CHECK(!tracks.TakeLost(&kTap, 2).has_value());
    tracks.Unprepared(&kTap, 2);
    CHECK(!tracks.TakeLost(&kTap, 2).has_value());
}

TEST_CASE(EffectTracks_ATrackPreparedOnceIsLeftToApple) {
    EffectTracks tracks;
    tracks.Prepared(&kTap, 1, {4096, {}});
    CHECK(!tracks.TakeLost(&kTap, 1).has_value());
    CHECK(!tracks.TakeLost(&kTap, 2).has_value());  // never prepared
    tracks.Unprepared(&kTap, 1);
    CHECK(!tracks.TakeLost(&kTap, 1).has_value());  // done with
}
