// Tests of a stereo song in a wider stream (src/core/audio/front_pair.hpp).

#include <vector>

#include "../../src/core/audio/front_pair.hpp"
#include "../test.hpp"

using namespace ampify::audio;

TEST_CASE(FrontPair_GoesOutOfAWideStreamAndBack) {
    const std::vector<float> wide = {.1f, .2f, 0, 0, 0, 0, 0, 0, .3f, .4f, 0, 0, 0, 0, 0, 0};
    CHECK(!HasMoreThanFrontPair(wide.data(), 2, 8));
    std::vector<float> stereo(4);
    TakeFrontPair(wide.data(), 2, 8, stereo.data());
    CHECK(stereo == std::vector<float>({.1f, .2f, .3f, .4f}));
    std::vector<float> back(16, 9.0f);  // what Windows left in its buffer
    PutFrontPair(stereo.data(), 2, 8, back.data());
    CHECK(back == wide);
}

TEST_CASE(FrontPair_KnowsASongInSurround) {
    std::vector<float> wide(3 * 6, 0.0f);
    CHECK(!HasMoreThanFrontPair(wide.data(), 3, 6));
    wide[2 * 6 + 2] = -0.2f;  // the center of the last frame
    CHECK(HasMoreThanFrontPair(wide.data(), 3, 6));
    CHECK(!HasMoreThanFrontPair(wide.data(), 2, 6));
}
