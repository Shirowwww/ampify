// The beats of a song: the grid read from Apple's analysis, a position placed on it, and its offset from the bass heard.

#include <cmath>
#include <optional>
#include <string>

#include "../../src/core/audio/beat_grid.hpp"
#include "../test.hpp"

namespace {

using ampify::Json;
namespace audio = ampify::audio;

bool Near(double a, double b, double by = 1e-6) { return std::abs(a - b) <= by; }

// `count` beats every `everyMs` from `fromMs`, a bar each four.
void Append(audio::BeatGrid& grid, double fromMs, double everyMs, int count) {
    for (int i = 0; i < count; i++) {
        grid.beats.push_back(fromMs + everyMs * i);
        if (i % 4 == 0) grid.bars.push_back(fromMs + everyMs * i);
    }
}

audio::BeatGrid Steady() {
    audio::BeatGrid grid;
    Append(grid, 1000, 500, 40);
    return grid;
}

audio::BeatGrid Read(const std::string& text) {
    std::optional<Json> json = Json::Parse(text);
    CHECK(json.has_value());
    return json ? audio::GridFromAnalysis(*json) : audio::BeatGrid{};
}

}  // namespace

TEST_CASE(BeatGrid_ReadsApplesBeatsAndDropsWhatIsNotATime) {
    audio::BeatGrid grid = Read(
        R"({"beats":{"beatsInMilliseconds":[500,1000,"x",1010,900,1500,-3,null,2000],"barsInMilliseconds":[500]}})");
    CHECK((grid.beats == std::vector<double>{500, 1000, 1500, 2000}));
    CHECK((grid.bars == std::vector<double>{500}));
    CHECK(Read("{}").beats.empty());
    CHECK(Read(R"({"beats":[1,2]})").beats.empty());
    CHECK(Read(R"({"beats":{"beatsInMilliseconds":[500]}})").beats.empty());  // one beat has no length
}

TEST_CASE(BeatGrid_PlacesAPositionInItsBeatAndItsBar) {
    const audio::BeatGrid grid = Steady();
    std::optional<audio::BeatPlace> place = audio::PlaceAt(grid, 1625);
    CHECK(place && place->beat == 1 && Near(place->phase, 0.25) && Near(place->bpm, 120));
    CHECK(place && place->barPhase && Near(*place->barPhase, 625.0 / 2000) && place->beatInBar == 2);
    CHECK(grid.OpensBar(4) && !grid.OpensBar(5) && !grid.OpensBar(400));

    // A seek is a position like another: nothing of the one before is left.
    place = audio::PlaceAt(grid, 11000);
    CHECK(place && place->beat == 20 && Near(place->phase, 0) && place->beatInBar == 1);
}

TEST_CASE(BeatGrid_HasNoBeatOutsideItsBeats) {
    audio::BeatGrid grid;
    Append(grid, 1000, 500, 4);
    Append(grid, 9000, 500, 4);  // a break without a beat in between
    CHECK(!audio::PlaceAt(grid, 999));
    CHECK(!audio::PlaceAt(grid, 5000));
    CHECK(!audio::PlaceAt(grid, 10500));
    CHECK(!audio::PlaceAt(grid, std::nan("")));
    CHECK(!audio::PlaceAt({}, 100));
    std::optional<audio::BeatPlace> last = audio::PlaceAt(grid, 2100);
    CHECK(last && Near(last->bpm, 120));  // the break does not count in the tempo
}

TEST_CASE(BeatGrid_FollowsATempoThatChanges) {
    audio::BeatGrid grid;
    Append(grid, 0, 500, 16);
    Append(grid, 8000, 400, 16);
    std::optional<audio::BeatPlace> slow = audio::PlaceAt(grid, 1100);
    std::optional<audio::BeatPlace> fast = audio::PlaceAt(grid, 10100);
    CHECK(slow && Near(slow->bpm, 120));
    CHECK(fast && Near(fast->bpm, 150));
    CHECK(fast && fast->beat == 21 && Near(fast->phase, 0.25));
}

TEST_CASE(GridOffset_LearnsHowLateTheBeatsAreHeard) {
    const audio::BeatGrid grid = Steady();
    audio::GridOffset offset;
    for (int i = 0; i < 7; i++) offset.Hear(grid, 1000 + 500 * i + 105 + (i % 3) * 5);
    CHECK(!offset.Settled() && offset.Ms() == 0);  // too few yet
    offset.Hear(grid, 1000 + 500 * 7 + 105);
    CHECK(offset.Settled() && Near(offset.Ms(), 110, 5));

    offset.Restart();
    CHECK(!offset.Settled() && Near(offset.Ms(), 110, 5));  // the next song starts from it
}

TEST_CASE(GridOffset_IgnoresABassThatDoesNotFollowTheBeat) {
    const audio::BeatGrid grid = Steady();
    audio::GridOffset between;
    for (int i = 0; i < 16; i++) between.Hear(grid, 1000 + 500 * i + 250);
    CHECK(!between.Settled() && between.Ms() == 0);

    audio::GridOffset loose;
    for (int i = 0; i < 16; i++) loose.Hear(grid, 1000 + 500 * i + (i % 4) * 90 - 135);
    CHECK(!loose.Settled() && loose.Ms() == 0);
}
