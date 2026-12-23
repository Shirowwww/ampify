// The beat behind Ampify.music.beat() and `on-song-beat`: read from the song's grid and the playback position, or from
// the sound, and the grid fetched only once asked for.

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/core/extensions/script_extension.hpp"
#include "../../src/core/player/beat_reading.hpp"
#include "../../src/core/player/song_beats.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

using ampify::BeatReading;
using ampify::NowPlaying;
using ampify::SongBeats;
namespace audio = ampify::audio;
using Source = ampify::BeatReading::Source;

bool Near(double a, double b, double by = 1e-6) { return std::abs(a - b) <= by; }

audio::BeatGrid Steady() {
    audio::BeatGrid grid;
    for (int i = 0; i < 100; i++) {
        grid.beats.push_back(500.0 * i);
        if (i % 4 == 0) grid.bars.push_back(500.0 * i);
    }
    return grid;
}

NowPlaying Song(int64_t positionMs, bool moving = true) {
    NowPlaying now;
    now.playing = moving;
    now.moving = moving;
    now.positionMs = positionMs;
    now.atMs = 10000;
    return now;
}

// Runs what SongBeats hands over when the test says so, as its thread would.
struct Later {
    std::vector<std::function<void()>> tasks;
    SongBeats::Run Run() {
        return [this](std::function<void()> task) { tasks.push_back(std::move(task)); };
    }
    void Finish() {
        for (auto& task : std::exchange(tasks, {})) task();
    }
};

struct FakeBeat : ampify::BeatHost {
    BeatReading reading;
    std::vector<bool> asked;
    std::vector<ampify::BeatWanted> wanted;
    BeatReading Beat(bool sound, ampify::BeatWanted source) override {
        asked.push_back(sound);
        wanted.push_back(source);
        return reading;
    }
};

}  // namespace

TEST_CASE(SongBeat_PhaseComesFromThePositionAndMovesOnWithTheClock) {
    const audio::BeatGrid grid = Steady();
    std::optional<BeatReading> beat = ampify::BeatFromSong(grid, {}, Song(4100), 10025);
    CHECK(beat && beat->source == Source::Song && beat->playing && beat->positionMs == 4125);
    CHECK(beat && Near(beat->phase, 0.25) && Near(beat->bpm, 120) && beat->beatInBar == 1);
    CHECK(beat && beat->confidence > 0.6 && beat->confidence < 1);
    // The beat just passed, then those of the next four seconds.
    CHECK(beat && beat->beats.size() == 9);
    if (beat && beat->beats.size() == 9) {
        CHECK(Near(beat->beats[0].inMs, -125) && beat->beats[0].bar);
        CHECK(Near(beat->beats[4].inMs, 1875) && beat->beats[4].bar && !beat->beats[3].bar);
    }
    // Right after a seek, the next reading is on the new place.
    beat = ampify::BeatFromSong(grid, {}, Song(20750), 10000);
    CHECK(beat && Near(beat->phase, 0.5) && beat->beatInBar == 2);
}

TEST_CASE(SongBeat_StandsStillInPause) {
    const audio::BeatGrid grid = Steady();
    for (int64_t nowMs : {10000, 10900}) {
        std::optional<BeatReading> beat = ampify::BeatFromSong(grid, {}, Song(4100, false), nowMs);
        CHECK(beat && !beat->playing && Near(beat->phase, 0.2) && beat->beats.empty());
    }
}

TEST_CASE(SongBeat_CountsThePlayersSpeedAndTheOffset) {
    const audio::BeatGrid grid = Steady();
    NowPlaying fast = Song(4000);
    fast.rate = 2;
    std::optional<BeatReading> beat = ampify::BeatFromSong(grid, {}, fast, 10000);
    CHECK(beat && Near(beat->bpm, 240) && beat->beats.size() > 1 && Near(beat->beats[1].inMs, 250));

    audio::GridOffset late;
    for (int i = 1; i < 12; i++) late.Hear(grid, 500 * i + 100);
    beat = ampify::BeatFromSong(grid, late, Song(4100), 10000);
    CHECK(beat && Near(beat->phase, 0) && beat->confidence == 1);
}

TEST_CASE(SongBeat_HasNothingOutsideTheGrid) {
    CHECK(!ampify::BeatFromSong({}, {}, Song(4100), 10000));
    CHECK(!ampify::BeatFromSong(Steady(), {}, Song(900000), 10000));
    CHECK(!ampify::HitFromSong(Steady(), {}, Song(900000), 10000));
}

TEST_CASE(SongBeat_GivesOnSongBeatOneHitABeatStrongerOnTheBar) {
    const audio::BeatGrid grid = Steady();
    std::optional<audio::BeatHit> bar = ampify::HitFromSong(grid, {}, Song(4100), 10000);
    std::optional<audio::BeatHit> same = ampify::HitFromSong(grid, {}, Song(4100), 10200);
    std::optional<audio::BeatHit> next = ampify::HitFromSong(grid, {}, Song(4100), 10450);
    CHECK(bar && same && next);
    if (!bar || !same || !next) return;
    CHECK(bar->count == same->count && next->count == bar->count + 1);
    CHECK(bar->atMs == 9900 && next->atMs == 10400);
    CHECK(bar->force > next->force);
}

TEST_CASE(SoundBeat_IsLessSureAndFadesOnceTheHitsStop) {
    const audio::BeatHit hit{3, 1.0f, 9900};
    BeatReading beat = ampify::BeatFromSound(hit, 120, 0.8, Song(4100), 10000);
    CHECK(beat.source == Source::Sound && Near(beat.phase, 0.2) && Near(beat.bpm, 120));
    CHECK(beat.confidence > 0 && beat.confidence <= 0.6 && !beat.barPhase && beat.beatInBar == 0);
    CHECK(beat.beats.size() > 1 && Near(beat.beats[1].inMs, 400));

    BeatReading later = ampify::BeatFromSound(hit, 120, 0.8, Song(4100), 12400);
    CHECK(later.source == Source::Sound && later.confidence < beat.confidence);
    CHECK(ampify::BeatFromSound(hit, 120, 0.8, Song(4100), 14000).source == Source::None);
    CHECK(ampify::BeatFromSound(hit, 0, 0, Song(4100), 10000).source == Source::None);
    CHECK(ampify::BeatFromSound(hit, 120, 0.8, Song(4100, false), 10000).beats.empty());
    CHECK(ampify::BeatFromSound({}, 120, 0.8, Song(4100), 10000).source == Source::None);
}

TEST_CASE(SongBeats_FetchesASongOnceAndNeverWaits) {
    Later later;
    int fetched = 0;
    SongBeats songs([&](const std::string& id) -> std::optional<audio::BeatGrid> {
        fetched++;
        return id == "111" ? Steady() : audio::BeatGrid{};
    }, later.Run());
    CHECK(!songs.For("", 0) && !songs.For("library", 0) && later.tasks.empty());
    CHECK(!songs.For("111", 0) && !songs.For("111", 100));
    CHECK(later.tasks.size() == 1);
    later.Finish();
    CHECK(songs.For("111", 200) && songs.For("111", 200)->beats.size() == 100);

    CHECK(!songs.For("222", 300));  // a song Apple has not analysed is not asked for again
    later.Finish();
    CHECK(!songs.For("222", 900000) && later.tasks.empty());
    CHECK(fetched == 2);
}

TEST_CASE(SongBeats_AsksAgainAWhileAfterAppleCouldNotBeReached) {
    Later later;
    bool online = false;
    SongBeats songs([&](const std::string&) { return online ? std::optional(Steady()) : std::nullopt; }, later.Run());
    CHECK(!songs.For("111", 1000));
    later.Finish();
    CHECK(!songs.For("111", 2000) && later.tasks.empty());
    online = true;
    CHECK(!songs.For("111", 40000) && later.tasks.size() == 1);
    later.Finish();
    CHECK(songs.For("111", 40001) != nullptr);
}

TEST_CASE(MusicBeat_NeedsPlayerReadAndListensOnlyWithAudioAnalyze) {
    ampify::test::ElementFixture<> f;
    FakeBeat beat;
    beat.reading = *ampify::BeatFromSong(Steady(), {}, Song(4100), 10000);
    f.host.beat = &beat;
    const std::string script = R"(
        try {
          const b = Ampify.music.beat();
          Ampify.log([b.source, b.playing, b.bpm, b.phase, b.beat, b.beats[0].at, b.beats[0].bar].join(" "));
        } catch (e) { Ampify.log("thrown " + e.name); })";
    auto denied = f.Make({.id = "none", .permissions = ""}, script);
    CHECK(denied->Start());
    CHECK(f.Logged("[none] thrown PermissionDenied"));
    auto reader = f.Make({.id = "reader", .permissions = R"("player.read")"}, script);
    CHECK(reader->Start());
    CHECK(f.Logged("[reader] song true 120 0.2 1 -100 true"));
    auto listener = f.Make({.id = "listener", .permissions = R"("player.read","audio.analyze")"}, script);
    CHECK(listener->Start());
    CHECK((beat.asked == std::vector<bool>{false, true}));

    f.host.beat = nullptr;  // the audio process
    auto engine = f.Make({.id = "engine", .permissions = R"("player.read")"},
                         "const b = Ampify.music.beat(); Ampify.log(b.source + ' ' + b.bpm + ' ' + b.beats.length);");
    CHECK(engine->Start());
    CHECK(f.Logged("[engine] none null 0"));
}

TEST_CASE(MusicBeat_AsksForOneReadingAlone) {
    using ampify::BeatWanted;
    ampify::test::ElementFixture<> f;
    FakeBeat beat;
    f.host.beat = &beat;
    auto theme = f.Make({.id = "theme", .permissions = R"("player.read","audio.analyze")"}, R"(
        for (const options of [undefined, { source: "song" }, { source: "sound" }, { source: "other" }, null]) {
          Ampify.music.beat(options);
        })");
    CHECK(theme->Start());
    CHECK((beat.wanted == std::vector<BeatWanted>{BeatWanted::Best, BeatWanted::Song, BeatWanted::Sound,
                                                  BeatWanted::Best, BeatWanted::Best}));
}
