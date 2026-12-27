// Animated covers start at once and loop without a wait (src/core/ui/video_start.*).
#include <cstdint>
#include <string>
#include <vector>

#include "../../src/core/ui/video_start.hpp"
#include "../test.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes Number(std::uint64_t value, int size) {
    Bytes out;
    for (int i = size - 1; i >= 0; i--) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    return out;
}

Bytes operator+(Bytes left, const Bytes& right) {
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

Bytes Box(const std::string& kind, const Bytes& content) {
    return Number(content.size() + 8, 4) + Bytes(kind.begin(), kind.end()) + content;
}

// A fragment of `track` at `time`, written in 4 bytes or in 8, and its pictures.
Bytes Fragment(int track, std::uint64_t time, bool wide = false) {
    const Bytes header = Box("tfhd", Number(0, 4) + Number(static_cast<std::uint64_t>(track), 4));
    const Bytes start = Box("tfdt", Bytes{static_cast<std::uint8_t>(wide), 0, 0, 0} + Number(time, wide ? 8 : 4));
    return Box("moof", Box("mfhd", Number(1, 8)) + Box("traf", header + start + Box("trun", Number(0, 12)))) +
           Box("mdat", Number(0x7466647400000000, 8));  // "tfdt" among the pictures is not a box
}

const Bytes kHead = Box("ftyp", Number(0, 8)) + Box("moov", Number(0, 40));

}  // namespace

TEST_CASE(VideoStart_FragmentsAreCountedFromTheFirstOne) {
    for (const bool wide : {false, true}) {
        Bytes file = kHead + Fragment(1, 250, wide) + Fragment(1, 323, wide) + Fragment(1, 396, wide);
        CHECK(ampify::StartVideoAtZero(file));
        CHECK(file == kHead + Fragment(1, 0, wide) + Fragment(1, 73, wide) + Fragment(1, 146, wide));
        CHECK(!ampify::StartVideoAtZero(file));  // nothing left to move
    }
}

TEST_CASE(VideoStart_EachTrackHasItsOwnStart) {
    Bytes file = kHead + Fragment(1, 250) + Fragment(2, 441000) + Fragment(1, 300) + Fragment(2, 441900);
    CHECK(ampify::StartVideoAtZero(file));
    CHECK(file == kHead + Fragment(1, 0) + Fragment(2, 0) + Fragment(1, 50) + Fragment(2, 900));
}

TEST_CASE(VideoStart_AFileCutShortOrOfAnotherKindIsNotBroken) {
    const Bytes whole = kHead + Fragment(1, 250) + Fragment(1, 323);
    for (std::size_t size = 0; size < whole.size(); size++) {
        Bytes cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size));
        ampify::StartVideoAtZero(cut);
        CHECK(cut.size() == size);
    }
    Bytes text(200, 'a');
    const Bytes before = text;
    CHECK(!ampify::StartVideoAtZero(text) && text == before);
    Bytes plain = kHead + Box("mdat", Number(1, 8));
    CHECK(!ampify::StartVideoAtZero(plain));
}
