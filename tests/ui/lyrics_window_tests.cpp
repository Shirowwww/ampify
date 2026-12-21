#include "../../src/core/ui/lyrics_window.hpp"
#include "../test.hpp"

using ampify::kAllLines;
using ampify::LyricLineShown;
using ampify::LyricLinesOf;
using ampify::LyricsCentringShift;
using ampify::SungSpan;
using ampify::SungLines;

namespace {

SungLines One(int line) { return {line, line}; }

}  // namespace

TEST_CASE(LyricsWindow_AllLinesShowByDefault) {
    for (int index = 0; index < 20; ++index) CHECK(LyricLineShown(index, One(7), kAllLines, kAllLines));
}

TEST_CASE(LyricsWindow_OneAboveAndTwoBelowTheSungLine) {
    CHECK(!LyricLineShown(5, One(7), 1, 2));
    CHECK(LyricLineShown(6, One(7), 1, 2));
    CHECK(LyricLineShown(7, One(7), 1, 2));
    CHECK(LyricLineShown(9, One(7), 1, 2));
    CHECK(!LyricLineShown(10, One(7), 1, 2));
}

// A duet sings two lines at once: "before" counts from the first of them, "after" from the last.
TEST_CASE(LyricsWindow_TwoLinesSungAtOnceBothShowWithTheirSurroundings) {
    const SungLines duet{7, 8};
    CHECK(!LyricLineShown(5, duet, 1, 1));
    CHECK(LyricLineShown(6, duet, 1, 1));
    CHECK(LyricLineShown(7, duet, 1, 1));
    CHECK(LyricLineShown(8, duet, 1, 1));
    CHECK(LyricLineShown(9, duet, 1, 1));
    CHECK(!LyricLineShown(10, duet, 1, 1));
    CHECK(LyricLineShown(8, duet, 0, 0));  // with no line around, both sung lines still show
}

TEST_CASE(LyricsWindow_BeforeTheFirstLineOnlyTheComingOnesShow) {
    CHECK(LyricLineShown(0, SungLines{}, 0, 2));
    CHECK(LyricLineShown(1, SungLines{}, 0, 2));
    CHECK(!LyricLineShown(2, SungLines{}, 0, 2));
}

TEST_CASE(LyricsWindow_TheSungLineMovesToTheMiddleOfTheLyricsArea) {
    // Apple keeps the sung line about a third of the way down an area 900 high: it moves down to the middle.
    CHECK_NEAR(LyricsCentringShift(SungSpan{300, 360}, 900, 2, 2, true), 450 - 330, 1e-9);
    // Already in the middle: nothing moves.
    CHECK_NEAR(LyricsCentringShift(SungSpan{420, 480}, 900, 1, 1, true), 0, 1e-9);
    // Below it (the first lines of a song): up.
    CHECK_NEAR(LyricsCentringShift(SungSpan{600, 660}, 900, 0, 3, true), 450 - 630, 1e-9);
    // A duet: the middle of both sung lines.
    CHECK_NEAR(LyricsCentringShift(SungSpan{300, 420}, 900, 2, 2, true), 90, 1e-9);
}

TEST_CASE(LyricsWindow_NothingMovesWhileASideShowsAllOrNothingIsSung) {
    CHECK_NEAR(LyricsCentringShift(SungSpan{300, 360}, 900, kAllLines, 1, true), 0, 1e-9);
    CHECK_NEAR(LyricsCentringShift(SungSpan{300, 360}, 900, 1, 1, false), 0, 1e-9);
    CHECK_NEAR(LyricsCentringShift(SungSpan{300, 360}, 0, 1, 1, true), 0, 1e-9);
}

// Apple scrolls the sung line to the top of its lines, which a top margin then puts lower: 412 in an area 1080 high
// (1.1792). A quick run of "next" left that margin at 0 and no line showed above the sung one.
TEST_CASE(LyricsWindow_TheLinesKeepHalfTheAreaAboveThemForTheLinesBefore) {
    CHECK_NEAR(ampify::LyricsTopRoom(0, 1080, 2, 2, false), 540, 1e-9);
    CHECK_NEAR(ampify::LyricsTopRoom(412, 1080, 2, 2, false), 540, 1e-9);
    CHECK_NEAR(ampify::LyricsTopRoom(700, 1080, 5, 0, false), 700, 1e-9);  // more than half: Apple's stays
}

TEST_CASE(LyricsWindow_AppleKeepsItsTopMarginWhileASideShowsAllLines) {
    CHECK_NEAR(ampify::LyricsTopRoom(0, 1080, kAllLines, 2, false), 0, 1e-9);
    CHECK_NEAR(ampify::LyricsTopRoom(412, 1080, 2, kAllLines, false), 412, 1e-9);
    CHECK_NEAR(ampify::LyricsTopRoom(60, 0, 2, 2, false), 60, 1e-9);  // not laid out yet
}

// Apple Music 1.1795 draws the lines sharp only where its margin puts the sung line (392 in an area 1087 high) and
// blurs them elsewhere: half the area put the sung line a line lower, under the blur.
TEST_CASE(LyricsWindow_AppleKeepsItsTopMarginWhereItBlursAroundTheSungLine) {
    CHECK_NEAR(ampify::LyricsTopRoom(391.6, 1087.2, 2, 2, true), 391.6, 1e-9);
    CHECK_NEAR(ampify::LyricsTopRoom(391.6, 1087.2, 5, 0, true), 391.6, 1e-9);
}

TEST_CASE(LyricsWindow_AScrollBeforeItsLineLightsIsNotFollowed) {
    // Apple scrolls, then lights the line: the scroll comes seconds after the line before it.
    CHECK(!ampify::ScrollFollowsSungLine(2400));
    CHECK(!ampify::ScrollFollowsSungLine(ampify::kScrollAfterLineMs));
    // A scroll right after its line is the one that brings it in place.
    CHECK(ampify::ScrollFollowsSungLine(0));
    CHECK(ampify::ScrollFollowsSungLine(40));
}

TEST_CASE(LyricsWindow_ASettingReadsAllOrZeroToFive) {
    CHECK(LyricLinesOf("all") == kAllLines);
    CHECK(LyricLinesOf("") == kAllLines);
    CHECK(LyricLinesOf("0") == 0);
    CHECK(LyricLinesOf("5") == 5);
    CHECK(LyricLinesOf("6") == kAllLines);
    CHECK(LyricLinesOf("12") == kAllLines);
}
