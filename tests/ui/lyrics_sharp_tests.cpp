// The words of Apple's lyrics laid on whole pixels (src/core/ui/lyrics_sharp.*).

#include <cmath>

#include "../../src/core/ui/lyrics_sharp.hpp"
#include "../test.hpp"

namespace {

bool Near(float a, float b) { return std::abs(a - b) < 0.001f; }

}  // namespace

TEST_CASE(LyricsSharp_APlaceMovesToTheNearestPixelOfItsScreen) {
    CHECK(Near(ampify::OnPixel(58.161f, 1.0f), 58.0f));
    CHECK(Near(ampify::OnPixel(8.7f, 1.0f), 9.0f));
    CHECK(Near(ampify::OnPixel(-8.7f, 1.0f), -9.0f));
    CHECK(Near(ampify::OnPixel(8.7f, 1.25f), 8.8f));  // 11 pixels
    CHECK(Near(ampify::OnPixel(8.7f, 0.0f), 8.7f));   // no screen known: left alone
}

TEST_CASE(LyricsSharp_ARiseIsWholePixelsAndNeverNothing) {
    CHECK(Near(ampify::RiseOnPixels(2.6f, 1.0f), 2.0f));
    CHECK(Near(ampify::RiseOnPixels(2.6f, 1.25f), 2.4f));  // 3 pixels
    CHECK(Near(ampify::RiseOnPixels(0.4f, 1.0f), 1.0f));
    CHECK(Near(ampify::RiseOnPixels(0.0f, 1.0f), 0.0f));
}

TEST_CASE(LyricsSharp_APictureOfAnotherScreenIsNotShownAsItIs) {
    CHECK(ampify::DrawnToSize(35.0f, 34.607f, 1.0f));
    CHECK(ampify::DrawnToSize(22.0f, 22.495f, 1.0f));
    CHECK(ampify::DrawnToSize(43.0f, 34.607f, 1.25f));
    CHECK(!ampify::DrawnToSize(35.0f, 34.607f, 1.25f));
    CHECK(!ampify::DrawnToSize(43.0f, 34.607f, 1.0f));
    CHECK(!ampify::DrawnToSize(35.0f, 0.0f, 1.0f));
}
