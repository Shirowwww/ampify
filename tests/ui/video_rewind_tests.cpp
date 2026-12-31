// A looping video goes back to its start before its end (src/core/ui/video_rewind.hpp).
#include <chrono>

#include "../../src/core/ui/video_rewind.hpp"
#include "../test.hpp"

using namespace std::chrono_literals;
using ampify::ui::CheckRewind;
using ampify::ui::RealEnd;
using ampify::ui::RewindCheck;

TEST_CASE(VideoRewind_GoesBackJustBeforeTheEnd) {
    CHECK(CheckRewind(8000ms, 7900ms).rewind);
    CHECK(CheckRewind(8000ms, 7985ms).rewind);
    CHECK(CheckRewind(8000ms, 8000ms).rewind);
    CHECK(!CheckRewind(8000ms, 7899ms).rewind);
}

TEST_CASE(VideoRewind_LooksAgainWhenTheEndComes) {
    CHECK(CheckRewind(8000ms, 7500ms) == (RewindCheck{false, 400ms}));
    CHECK(CheckRewind(8000ms, 7899ms) == (RewindCheck{false, 10ms}));  // never a wait of nothing
    CHECK(CheckRewind(8000ms, 0ms) == (RewindCheck{false, 1000ms}));   // it may be paused or moved meanwhile
}

TEST_CASE(VideoRewind_LeavesAClosedOrVeryShortVideoAlone) {
    CHECK(CheckRewind(0ms, 0ms) == (RewindCheck{false, 1000ms}));
    CHECK(CheckRewind(999ms, 990ms) == (RewindCheck{false, 1000ms}));
}

TEST_CASE(VideoRewind_LearnsTheEndOfAStreamShorterThanItSays) {
    CHECK(RealEnd(7333ms, 6900ms, 300ms, 170ms) == 7030ms);   // it started again by itself at 7.03 s
    CHECK(RealEnd(7333ms, 6900ms, 300ms, 7200ms) == 7333ms);  // still in the same lap
}

TEST_CASE(VideoRewind_KeepsTheDurationWhenTheVideoWasMovedOrPaused) {
    CHECK(RealEnd(8000ms, 3000ms, 500ms, 0ms) == 8000ms);      // sent back from the middle
    CHECK(RealEnd(8000ms, 7500ms, 60000ms, 100ms) == 8000ms);  // paused for a minute between the two looks
    CHECK(RealEnd(8000ms, 7900ms, 100ms, 0ms) == 8000ms);      // the announced end is the real one
}
