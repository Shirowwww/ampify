// The portable half of the Windows player: the slots of Apple's player checked against the winmd list, the mapping of
// raw readings to PlayerSnapshot, the command routes, the queue model, and Ampify.player.queue / toggle with a fake host.

#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/core/player/amp_abi.hpp"
#include "../../src/core/extensions/manifest.hpp"
#include "../../src/core/player/player_model.hpp"
#include "../../src/core/player/player_modes.hpp"
#include "../../src/core/player/player_queue.hpp"
#include "../../src/core/player/player_watch.hpp"
#include "../../src/core/extensions/script_extension.hpp"
#include "../fake_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

void ReadWinmdList(std::istream& file, std::map<std::string, std::vector<std::string>>& types) {
    std::string line, current;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("  methods: ", 0) == 0) {
            std::istringstream list(line.substr(11));
            for (std::string name; std::getline(list, name, ',');) {
                size_t start = name.find_first_not_of(' ');
                types[current].push_back(start == std::string::npos ? "" : name.substr(start));
            }
        } else if (!line.empty() && line[0] != ' ') {
            current = line;
        }
    }
}

// "AMP.Services.IPlayer" -> its methods, in order, from the lists of tests/data/apple/winmd/ (1.1792) or of one of its
// version folders.
std::map<std::string, std::vector<std::string>> WinmdMethods(const std::string& version = "1.1792") {
    fs::path folder = fs::path(AMPIFY_SOURCE_DIR) / "tests" / "data" / "apple" / "winmd";
    if (version != "1.1792") folder /= version;
    std::map<std::string, std::vector<std::string>> types;
    for (const char* name : {"AMP.Core.txt", "AMP.Services.txt", "AMP.UI.Views.txt", "AMP.UI.Controls.txt"}) {
        std::ifstream file(folder / name);
        ReadWinmdList(file, types);
    }
    return types;
}

int SlotIn(const std::vector<std::string>& methods, const std::string& method) {
    for (size_t i = 0; i < methods.size(); ++i) {
        if (methods[i] == method) return ampify::amp::kInspectableSlots + static_cast<int>(i);
    }
    return -1;
}

void CheckSlot(const std::map<std::string, std::vector<std::string>>& types, const std::string& where,
               const char* interfaceName, const char* method, int expected) {
    auto found = types.find(interfaceName);
    if (found == types.end()) {
        ampify::test::ReportFailure(__FILE__, __LINE__, where + ": type missing from the winmd: " + interfaceName);
        return;
    }
    int slot = SlotIn(found->second, method);
    if (slot != expected) {
        ampify::test::ReportFailure(__FILE__, __LINE__, where + ": " + interfaceName + "." + method + " : slot " +
                                                         std::to_string(expected) + ", winmd " + std::to_string(slot));
    }
}

struct Fixture : ampify::test::ElementFixture<> {
    std::unique_ptr<ampify::ScriptExtension> Make(const std::string& id, const std::string& permissions,
                                               const std::string& main) {
        return ElementFixture<>::Make({.id = id, .permissions = permissions}, main);
    }
};

// A host with a queue, as the Windows host offers it.
struct QueueFakeHost : ampify::test::FakeHost, ampify::QueueHost {
    ampify::QueueSnapshot queue;
    std::vector<std::string> added;    // "id|next" or "id|last"
    std::vector<std::string> removed;
    std::vector<std::string> moved;
    bool accept = true;

    ampify::QueueSnapshot Queue() override { return queue; }
    ampify::QueueResult AddToQueue(const std::string& trackId, ampify::QueuePosition position) override {
        added.push_back(trackId + (position == ampify::QueuePosition::Next ? "|next" : "|last"));
        return {accept, accept ? "" : "not now"};
    }
    ampify::QueueResult RemoveFromQueue(const std::string& itemId) override {
        removed.push_back(itemId);
        return {accept, accept ? "" : "not now"};
    }
    ampify::QueueResult MoveInQueue(const std::string& itemId, const std::string& beforeItemId) override {
        moved.push_back(itemId + "<" + beforeItemId);
        return {accept, accept ? "" : "not now"};
    }
    void* QueryCapability(std::string_view name) override {
        if (void* found = Offer<ampify::QueueHost>(name, this)) return found;
        return FakeHost::QueryCapability(name);
    }
};

struct QueueFixture : Fixture {
    QueueFakeHost queueHost;
    std::unique_ptr<ampify::ScriptExtension> MakeWithQueue(const std::string& id, const std::string& permissions,
                                                        const std::string& main) {
        return ElementFixture<>::Make({.id = id, .permissions = permissions}, main, queueHost);
    }
};

// A host with Apple's player speed, as the Windows host offers it: it notes what it is asked, in order.
struct RateFakeHost : ampify::test::FakeHost, ampify::PlayerRateHost {
    std::vector<std::string> asked;
    bool preserves = true;

    bool SetRate(double rate) override {
        asked.push_back("rate " + std::to_string(rate).substr(0, 4));
        return true;
    }
    double Rate() override { return 1; }
    bool SetPreservesPitch(bool keep) override {
        asked.push_back(keep ? "keep" : "follow");
        preserves = keep;
        return true;
    }
    bool PreservesPitch() override { return preserves; }
    void* QueryCapability(std::string_view name) override {
        if (void* found = Offer<ampify::PlayerRateHost>(name, this)) return found;
        return FakeHost::QueryCapability(name);
    }
};

struct RateFixture : Fixture {
    RateFakeHost rateHost;
    std::unique_ptr<ampify::ScriptExtension> MakeWithRate(const std::string& id, const std::string& permissions,
                                                       const std::string& main) {
        return ElementFixture<>::Make({.id = id, .permissions = permissions}, main, rateHost);
    }
};

ampify::AmpReading Reading() {
    ampify::AmpReading reading;
    reading.playing = true;
    reading.hasItem = true;
    reading.title = "Title";
    reading.artist = "Artist";
    reading.album = "Album";
    reading.positionRaw = 600'000'000;   // 60 s in 100 ns
    reading.durationRaw = 1'800'000'000; // 180 s
    reading.audioFormat = static_cast<int32_t>(ampify::amp::AudioFormat::DolbyAtmos);
    reading.queueItemId = 42;
    return reading;
}

}  // namespace

TEST_CASE(AmpAbi_EverySlotMatchesTheMethodOrderOfTheWinmd) {
    for (const char* version : {"1.1792", "1.1795"}) {
        auto types = WinmdMethods(version);
        CHECK(!types.empty());
        for (const ampify::amp::SlotEvidence& evidence : ampify::amp::kSlotEvidence) {
            CheckSlot(types, version, evidence.interfaceName, evidence.method, evidence.slot);
        }
    }
}

TEST_CASE(AmpAbi_EachVersionLayoutMatchesTheWinmdOfItsVersion) {
    std::map<std::string, std::map<std::string, std::vector<std::string>>> lists;
    for (const ampify::amp::VersionedSlotEvidence& evidence : ampify::amp::kVersionedSlotEvidence) {
        auto& types = lists[evidence.version];
        if (types.empty()) types = WinmdMethods(evidence.version);
        CheckSlot(types, evidence.version, evidence.interfaceName, evidence.method, evidence.slot);
    }
    CHECK(lists.size() == 2);
}

TEST_CASE(PlayerModel_SplitsArtistAndAlbumOnTheEmDash) {
    auto [artist, album] = ampify::SplitArtistAlbum("Billie Eilish \xE2\x80\x94 WHEN WE ALL FALL ASLEEP");
    CHECK(artist == "Billie Eilish");
    CHECK(album == "WHEN WE ALL FALL ASLEEP");
    auto [alone, none] = ampify::SplitArtistAlbum("Daft Punk");
    CHECK(alone == "Daft Punk" && none.empty());

    ampify::AmpReading reading;
    reading.hasItem = true;
    reading.title = "bad guy";
    reading.subtitle = "Billie Eilish \xE2\x80\x94 WHEN WE ALL FALL ASLEEP";
    ampify::PlayerSnapshot snapshot = ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Unknown);
    CHECK(snapshot.track && snapshot.track->artist == "Billie Eilish");
    CHECK(snapshot.track && snapshot.track->album == "WHEN WE ALL FALL ASLEEP");
}

TEST_CASE(AmpAbi_TheAudioFormatEnumHasTheFieldsTheMappingAssumes) {
    std::ifstream file(fs::path(AMPIFY_SOURCE_DIR) / "tests" / "data" / "apple" / "winmd" / "AMP.Services.txt");
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    using ampify::amp::AudioFormat;
    auto value = [](AudioFormat format) { return std::to_string(static_cast<int>(format)); };
    const std::string fields = "fields: Other = " + value(AudioFormat::Other) + ", Lossless = " +
                               value(AudioFormat::Lossless) + ", HiResLossless = " + value(AudioFormat::HiResLossless) +
                               ", DolbyAtmos = " + value(AudioFormat::DolbyAtmos) + ", Spatial = " +
                               value(AudioFormat::Spatial) + ", Surround = " + value(AudioFormat::Surround);
    CHECK(text.find("AMP.Services.CommonModels.AudioFormat\n  " + fields) != std::string::npos ||
          text.find("AMP.Services.CommonModels.AudioFormat\r\n  " + fields) != std::string::npos);
}

// The value comes from the winmd's constant, not from the field's place: Any and None are both 0 (issue #5).
TEST_CASE(AmpAbi_TheLyricsSourceEnumPutsStoreSyllableWhereTheKernelAsks) {
    std::ifstream file(fs::path(AMPIFY_SOURCE_DIR) / "tests" / "data" / "apple" / "winmd" / "AMP.Services.txt");
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::string fields = "fields: Any = 0, None = 0, UserCustom = 1, Store = 2, StoreSyllable = " +
                               std::to_string(ampify::amp::slot::kLyricsSourceStoreSyllable);
    CHECK(text.find("AMP.Services.CommonModels.LyricsSource\n  " + fields) != std::string::npos ||
          text.find("AMP.Services.CommonModels.LyricsSource\r\n  " + fields) != std::string::npos);
}

TEST_CASE(PlayerModel_TheTimeUnitComesFromTheSmtcLengthWhenThereIsOne) {
    using ampify::AmpTimeUnit;
    CHECK(ampify::DetectAmpTimeUnit(1'800'000'000, 180'000) == AmpTimeUnit::Ticks100ns);
    CHECK(ampify::DetectAmpTimeUnit(180'000, 180'000) == AmpTimeUnit::Milliseconds);
    CHECK(ampify::DetectAmpTimeUnit(180, 180'000) == AmpTimeUnit::Seconds);
    // Without SMTC: a song lasts between 20 s and 10 h.
    CHECK(ampify::DetectAmpTimeUnit(1'800'000'000, std::nullopt) == AmpTimeUnit::Ticks100ns);
    CHECK(ampify::DetectAmpTimeUnit(180'000, std::nullopt) == AmpTimeUnit::Milliseconds);
    CHECK(ampify::DetectAmpTimeUnit(180, std::nullopt) == AmpTimeUnit::Seconds);
    CHECK(ampify::DetectAmpTimeUnit(0, 180'000) == AmpTimeUnit::Unknown);
    // SMTC describes another track (too far from every unit): the duration alone decides.
    CHECK(ampify::DetectAmpTimeUnit(180'000, 5) == AmpTimeUnit::Milliseconds);
    CHECK(ampify::AmpTimeToMs(1'800'000'000, AmpTimeUnit::Ticks100ns) == 180'000);
    CHECK(ampify::AmpTimeToMs(-5, AmpTimeUnit::Milliseconds) == 0);
}

TEST_CASE(PlayerModel_AnAppleReadingBecomesASnapshot) {
    ampify::PlayerSnapshot s = ampify::SnapshotFromAmp(Reading(), ampify::AmpTimeUnit::Ticks100ns);
    CHECK(s.source == "apple");
    CHECK(s.playing);
    CHECK(s.positionMs == 60'000);
    CHECK(s.durationMs == 180'000);
    CHECK(s.track.has_value());
    CHECK(s.track->title == "Title");
    CHECK(s.track->artist == "Artist");
    CHECK(s.track->album == "Album");
    CHECK(s.track->variantId == "dolby-atmos");
    CHECK(s.track->atmos);
    CHECK(!s.track->lossless);
    CHECK(s.track->queueItemId == "42");
    CHECK(s.track->id == ampify::TrackIdOf("Title", "Artist", "Album"));
    CHECK(s.track->id.size() == 18 && s.track->id.rfind("t-", 0) == 0);
}

TEST_CASE(PlayerModel_AppleFormatsMapToLosslessAndAtmos) {
    using ampify::amp::AudioFormat;
    CHECK(ampify::IsLosslessFormat(static_cast<int32_t>(AudioFormat::Lossless)));
    CHECK(ampify::IsLosslessFormat(static_cast<int32_t>(AudioFormat::HiResLossless)));
    CHECK(!ampify::IsLosslessFormat(static_cast<int32_t>(AudioFormat::DolbyAtmos)));
    CHECK(ampify::IsAtmosFormat(static_cast<int32_t>(AudioFormat::DolbyAtmos)));
    CHECK(!ampify::IsAtmosFormat(static_cast<int32_t>(AudioFormat::Spatial)));
    CHECK(ampify::VariantOfAudioFormat(2) == "hi-res-lossless");
    CHECK(ampify::VariantOfAudioFormat(0) == "other");
    CHECK(ampify::VariantOfAudioFormat(9) == "format-9");
}

TEST_CASE(PlayerModel_AppleSampleRateAndBitDepthAreRead) {
    CHECK(ampify::ParseSampleRateHz("192 kHz") == 192000);
    CHECK(ampify::ParseSampleRateHz("44,1 kHz") == 44100);
    CHECK(ampify::ParseSampleRateHz("44.1kHz") == 44100);
    CHECK(ampify::ParseSampleRateHz("96000") == 96000);
    CHECK(ampify::ParseSampleRateHz("48") == 48000);  // a bare small number is in kHz
    CHECK(ampify::ParseSampleRateHz("96000 Hz") == 96000);
    CHECK(ampify::ParseSampleRateHz("500 Hz") == 500);  // Hz said: not taken for kHz
    CHECK(ampify::ParseSampleRateHz("192 KHZ") == 192000);
    CHECK(ampify::ParseSampleRateHz("") == 0);
    CHECK(ampify::ParseSampleRateHz("kHz") == 0);
    CHECK(ampify::ParseSampleRateHz("99999999 kHz") == 0);  // past any real rate
    CHECK(ampify::ParseBitDepth("24-bit") == 24);
    CHECK(ampify::ParseBitDepth("24 bits") == 24);
    CHECK(ampify::ParseBitDepth("16") == 16);
    CHECK(ampify::ParseBitDepth("") == 0);
    CHECK(ampify::ParseBitDepth("bits") == 0);
    CHECK(ampify::ParseBitDepth("4096") == 0);

    ampify::AmpReading reading = Reading();
    reading.sampleRate = "96 kHz";
    reading.bitDepth = "";
    ampify::PlayerSnapshot s = ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns);
    CHECK(s.track->sampleRate == 96000);
    CHECK(s.track->bitDepth == 0);
    std::string json = ampify::PlayerJson(s).Dump();
    CHECK(json.find("\"sampleRate\":96000") != std::string::npos);
    CHECK(json.find("\"catalogId\":\"\"") != std::string::npos);
    CHECK(json.find("\"contentRating\":\"\"") != std::string::npos);
    CHECK(json.find("\"bitDepth\":0") != std::string::npos);
}

TEST_CASE(PlayerModel_TheCatalogIdAndTheExplicitMarkReachTheTrack) {
    CHECK(ampify::ContentRatingOf(1) == "explicit");
    CHECK(ampify::ContentRatingOf(2) == "clean");
    CHECK(ampify::ContentRatingOf(0).empty());
    CHECK(ampify::ContentRatingOf(7).empty());
    ampify::AmpReading reading = Reading();
    reading.catalogId = "1111354162";
    reading.explicitState = 1;
    ampify::PlayerSnapshot s = ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns);
    CHECK(s.track->catalogId == "1111354162");
    CHECK(s.track->contentRating == "explicit");
    std::string json = ampify::PlayerJson(s).Dump();
    CHECK(json.find("\"catalogId\":\"1111354162\",\"contentRating\":\"explicit\"") != std::string::npos);
}

TEST_CASE(PlayerModel_TheStateTellsHowLongTheInterfaceHasNotAnswered) {
    ampify::PlayerSnapshot s = ampify::SnapshotFromAmp(Reading(), ampify::AmpTimeUnit::Ticks100ns);
    CHECK(ampify::PlayerJson(s).Dump().find("\"interfaceStalledMs\":0") != std::string::npos);

    s.interfaceStalledMs = 4200;

    CHECK(ampify::PlayerJson(s).Dump().find("\"interfaceStalledMs\":4200") != std::string::npos);
}

TEST_CASE(PlayerModel_PausedOrPlaceholderAppleReadings) {
    ampify::AmpReading reading = Reading();
    reading.paused = true;  // Apple can say playing and paused while it buffers: paused wins
    CHECK(!ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns).playing);

    reading = Reading();
    reading.placeholder = true;
    ampify::PlayerSnapshot s = ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns);
    CHECK(!s.track.has_value());
    CHECK(s.source == "apple");

    reading = Reading();
    reading.hasItem = false;
    CHECK(!ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns).track.has_value());

    reading = Reading();
    reading.positionRaw = reading.durationRaw + 50'000'000;  // a position past the end is kept at the end
    CHECK(ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns).positionMs == 180'000);
}

TEST_CASE(PlayerModel_AppleMusicsSmtcArtistHoldsTheAlbumToo) {
    // Apple Music writes "Artist — Album" in the session's artist and leaves its album empty.
    ampify::SmtcReading reading;
    reading.status = ampify::kSmtcPlaying;
    reading.title = "Rollout (feat. Jeune Morty)";
    reading.artist = "ELIESG \xE2\x80\x94 <333*";
    ampify::PlayerSnapshot s = ampify::SnapshotFromSmtc(reading);
    CHECK(s.track && s.track->artist == "ELIESG" && s.track->album == "<333*");
    CHECK(s.track->id == ampify::TrackIdOf("Rollout (feat. Jeune Morty)", "ELIESG", "<333*"));

    reading.album = "Real album";  // a player that fills the album keeps its artist as it is
    s = ampify::SnapshotFromSmtc(reading);
    CHECK(s.track->artist == "ELIESG \xE2\x80\x94 <333*" && s.track->album == "Real album");
}

TEST_CASE(PlayerModel_AnSmtcReadingMovesOnWhilePlaying) {
    ampify::SmtcReading reading;
    reading.status = ampify::kSmtcPlaying;
    reading.title = "Title";
    reading.artist = "Artist";
    reading.album = "Album";
    reading.endTicks = 1'800'000'000;
    reading.positionTicks = 600'000'000;
    reading.lastUpdated = 1'000'000'000;
    reading.now = reading.lastUpdated + 20'000'000;  // 2 s later
    ampify::PlayerSnapshot s = ampify::SnapshotFromSmtc(reading);
    CHECK(s.source == "smtc");
    CHECK(s.playing);
    CHECK(s.positionMs == 62'000);
    CHECK(s.durationMs == 180'000);
    CHECK(s.track->id == ampify::TrackIdOf("Title", "Artist", "Album"));  // the same id as from Apple's player
    CHECK(s.track->queueItemId.empty());
    CHECK(s.track->variantId.empty());

    reading.status = ampify::kSmtcPaused;  // paused: no extrapolation
    CHECK(ampify::SnapshotFromSmtc(reading).positionMs == 60'000);
    CHECK(!ampify::SnapshotFromSmtc(reading).playing);

    reading.status = ampify::kSmtcPlaying;
    reading.now = reading.lastUpdated + 10'000'000'000;  // far past the end
    CHECK(ampify::SnapshotFromSmtc(reading).positionMs == 180'000);

    // A song that never started (loading, or a stream that never comes) stays at 0: Apple renews the timeline about
    // once a second once a song is heard.
    reading.positionTicks = 0;
    reading.now = reading.lastUpdated + 100'000'000;  // 10 s at 0
    CHECK(ampify::SnapshotFromSmtc(reading).positionMs == 0);
    reading.now = reading.lastUpdated + 5'000'000;  // half a second after it was set at 0: counted on
    CHECK(ampify::SnapshotFromSmtc(reading).positionMs == 500);

    reading.title.clear();
    reading.artist.clear();
    CHECK(!ampify::SnapshotFromSmtc(reading).track.has_value());

    // Nothing playing: Apple Music 1.7 publishes a stopped entry, "Not Playing" in its own language, with no artist and
    // no length. It is no song.
    ampify::SmtcReading idle;
    idle.status = ampify::kSmtcPaused;
    idle.title = "\xC3\x80 l'arr\xC3\xAAt";  // "À l'arrêt", the French one
    CHECK(!ampify::SnapshotFromSmtc(idle).track.has_value());
    idle.artist = "Artist";  // a real entry with an artist stays one, even without a length
    CHECK(ampify::SnapshotFromSmtc(idle).track.has_value());
}

TEST_CASE(PlayerModel_ANewQueueEntryOfTheSameSongIsATrackChange) {
    ampify::PlayerWatcher watcher;
    ampify::AmpReading reading = Reading();
    watcher.Poll(ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns));
    CHECK(watcher.Poll(ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns)).empty());
    reading.queueItemId = 43;
    auto events = watcher.Poll(ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns));
    CHECK(events.size() == 1 && events[0] == "trackchange");
    reading.paused = true;
    events = watcher.Poll(ampify::SnapshotFromAmp(reading, ampify::AmpTimeUnit::Ticks100ns));
    CHECK(events.size() == 1 && events[0] == "statechange");
}

TEST_CASE(PlayerModel_PlayWhilePlayingIsAlreadyDone) {
    ampify::PlayerSnapshot known;
    known.source = "smtc";
    known.playing = true;
    ampify::RouteAvailability all{true, true, true};
    CHECK(ampify::PlanCommand(ampify::PlayerCommand::Play, 0, known, all).alreadyDone);
    CHECK(!ampify::PlanCommand(ampify::PlayerCommand::Pause, 0, known, all).alreadyDone);
    known.playing = false;
    CHECK(ampify::PlanCommand(ampify::PlayerCommand::Pause, 0, known, all).alreadyDone);
}

TEST_CASE(PlayerModel_RoutesAreAppleThenSmtcThenTheMediaKey) {
    ampify::PlayerSnapshot known;
    known.source = "apple";
    known.playing = true;
    ampify::CommandPlan plan = ampify::PlanCommand(ampify::PlayerCommand::Pause, 0, known, {true, true, true});
    CHECK(plan.steps.size() == 3);
    CHECK(plan.steps[0].route == ampify::CommandRoute::Apple);
    CHECK(plan.steps[1].route == ampify::CommandRoute::Smtc);
    CHECK(plan.steps[2].route == ampify::CommandRoute::MediaKey);
    CHECK(plan.steps[2].key == ampify::CommandStep::Key::PlayPause);

    plan = ampify::PlanCommand(ampify::PlayerCommand::Next, 0, known, {false, false, true});
    CHECK(plan.steps.size() == 1 && plan.steps[0].key == ampify::CommandStep::Key::Next);
    plan = ampify::PlanCommand(ampify::PlayerCommand::Previous, 0, ampify::PlayerSnapshot{}, {false, true, true});
    CHECK(plan.steps.size() == 2 && plan.steps[1].key == ampify::CommandStep::Key::Previous);
}

TEST_CASE(PlayerModel_TheToggleKeyWaitsForAKnownState) {
    // Unknown state: the play/pause key could stop the music instead of starting it.
    ampify::CommandPlan plan = ampify::PlanCommand(ampify::PlayerCommand::Play, 0, ampify::PlayerSnapshot{}, {false, false, true});
    CHECK(!plan.alreadyDone);
    CHECK(plan.steps.empty());
    plan = ampify::PlanCommand(ampify::PlayerCommand::Play, 0, ampify::PlayerSnapshot{}, {false, true, true});
    CHECK(plan.steps.size() == 1 && plan.steps[0].route == ampify::CommandRoute::Smtc);
}

TEST_CASE(PlayerModel_SeekGoesThroughApplesPlayerThenSmtcWithinTheTrack) {
    ampify::PlayerSnapshot known;
    known.source = "apple";
    known.durationMs = 180'000;
    ampify::CommandPlan plan = ampify::PlanCommand(ampify::PlayerCommand::Seek, 999'999, known, {true, true, true});
    CHECK(plan.steps.size() == 2 && plan.steps[0].route == ampify::CommandRoute::Apple &&
          plan.steps[1].route == ampify::CommandRoute::Smtc);
    CHECK(plan.seekMs == 180'000);
    CHECK(ampify::PlanCommand(ampify::PlayerCommand::Seek, -5, known, {true, true, true}).seekMs == 0);
    plan = ampify::PlanCommand(ampify::PlayerCommand::Seek, 1000, known, {false, true, true});
    CHECK(plan.steps.size() == 1 && plan.steps[0].route == ampify::CommandRoute::Smtc);
    CHECK(ampify::PlanCommand(ampify::PlayerCommand::Seek, 1000, known, {false, false, true}).steps.empty());
}

TEST_CASE(PlayerQueue_SectionsIdsAndPositions) {
    CHECK(ampify::QueueSectionFromKind(2) == ampify::QueueSection::Current);
    CHECK(ampify::QueueSectionFromKind(5) == ampify::QueueSection::Autoplay);
    CHECK(ampify::QueueSectionFromKind(77) == ampify::QueueSection::Unknown);
    CHECK(std::string(ampify::QueueSectionName(ampify::QueueSection::NextAdded)) == "next-added");
    CHECK(ampify::IsValidQueueId("1440833098"));
    CHECK(ampify::IsValidQueueId("t-0123456789abcdef"));
    CHECK(!ampify::IsValidQueueId(""));
    CHECK(!ampify::IsValidQueueId("a b"));
    CHECK(!ampify::IsValidQueueId(std::string(129, 'a')));
    CHECK(!ampify::IsValidQueueId("é"));
    CHECK(ampify::IsCatalogId("1440833098"));
    CHECK(!ampify::IsCatalogId(""));
    CHECK(!ampify::IsCatalogId("14408a3098"));
    CHECK(!ampify::IsCatalogId("1\"}]"));
    CHECK(!ampify::IsCatalogId(std::string(20, '1')));
    CHECK(!ampify::IsCatalogId("0"));  // what Apple gives a file that is not in the catalog
    ampify::QueuePosition position = ampify::QueuePosition::Next;
    CHECK(ampify::ParseQueuePosition("", position) && position == ampify::QueuePosition::Last);
    CHECK(ampify::ParseQueuePosition("next", position) && position == ampify::QueuePosition::Next);
    CHECK(!ampify::ParseQueuePosition("first", position));
}

TEST_CASE(PlayerQueue_JsonSaysWhatTheHostKnows) {
    ampify::QueueSnapshot snapshot;
    snapshot.source = "apple";
    snapshot.reason = "partielle";
    snapshot.items.push_back(
        {"42", "Title", "Artist", 180'000, ampify::QueueSection::Current, "1440833098", "Album"});
    CHECK(ampify::QueueJson(snapshot, true).Dump() ==
          R"({"available":true,"complete":false,"source":"apple","reason":"partielle","items":[{"id":"42",)"
          R"("title":"Title","artist":"Artist","album":"Album","durationMs":180000,"section":"current",)"
          R"("catalogId":"1440833098","libraryId":"","artwork":""}]})");
    std::string none = ampify::QueueJson(ampify::QueueSnapshot{}, false).Dump();
    CHECK(none.find(R"("available":false)") != std::string::npos);
    CHECK(none.find(R"("items":[])") != std::string::npos);
}

TEST_CASE(PlayerQueue_AnEntryCarriesTheAddressOfTheArtworkAppleGives) {
    ampify::AmpQueueEntry entry;
    entry.id = 42;
    entry.sectionKind = 4;
    entry.title = "Soon";
    entry.subtitle = "Band \xE2\x80\x94 Record";
    entry.artwork.uri = "https://is1-ssl.mzstatic.com/image/thumb/a/{w}x{h}{c}.{f}";
    entry.artwork.cropCode = "bb";
    entry.artwork.format = "jpg";
    ampify::QueueItem item = ampify::QueueItemFromAmp(entry);
    CHECK(item.id == "42");
    CHECK(item.section == ampify::QueueSection::Next);
    CHECK(item.artist == "Band" && item.album == "Record");
    CHECK(item.artwork == "https://is1-ssl.mzstatic.com/image/thumb/a/1000x1000bb.jpg");

    ampify::QueueSnapshot snapshot;
    snapshot.items.push_back(item);
    CHECK(ampify::QueueJson(snapshot, true).Dump().find(R"("artwork":"https://is1-ssl.mzstatic.com/image/thumb/a/1000x1000bb.jpg")") !=
          std::string::npos);
}

TEST_CASE(PlayerQueue_AnEntryDurationIsReadInTheMeasuredUnitWhateverItsLength) {
    ampify::AmpQueueEntry entry;
    entry.durationRaw = 15'000;  // a 15 s jingle, which a guess from the value alone takes for seconds
    CHECK(ampify::QueueItemFromAmp(entry).durationMs == 15'000);
    entry.durationRaw = 240'000;
    CHECK(ampify::QueueItemFromAmp(entry).durationMs == 240'000);
    entry.durationRaw = 0;
    CHECK(ampify::QueueItemFromAmp(entry).durationMs == 0);
}

TEST_CASE(PlayerQueue_AnEntryWhoseArtworkAppleKeepsInternalIsLoadedThroughApple) {
    ampify::AmpQueueEntry entry;
    entry.id = 42;
    CHECK(ampify::QueueItemFromAmp(entry).artwork.empty());
    entry.hasArtwork = true;
    entry.artwork.uri = "ms-appdata:///local/cover.jpg";
    CHECK(ampify::QueueItemFromAmp(entry).artwork == "artwork:42");
}

TEST_CASE(PlayerQueue_AnArtworkSourceNamesThePlayingSongOrOneQueueEntry) {
    auto entry = [](std::string_view source) -> std::optional<std::uint64_t> {
        std::optional<ampify::AppleArtwork> apple = ampify::ParseAppleArtworkSource(source);
        return apple ? apple->queueItem : std::nullopt;
    };
    CHECK(ampify::AppleArtworkSource({7}) == "artwork:7");
    CHECK(ampify::AppleArtworkSource({}) == "artwork");
    CHECK(entry("artwork:18446744073709551615") == std::optional<std::uint64_t>(18446744073709551615ull));
    CHECK(ampify::ParseAppleArtworkSource("artwork") && !ampify::ParseAppleArtworkSource("artwork")->queueItem);
    CHECK(!ampify::ParseAppleArtworkSource("artwork:"));
    CHECK(!ampify::ParseAppleArtworkSource("artwork:12a"));
    CHECK(!ampify::ParseAppleArtworkSource("artwork:-3"));
    CHECK(!ampify::ParseAppleArtworkSource("artwork:18446744073709551616"));
    CHECK(!ampify::ParseAppleArtworkSource("artworks"));
    CHECK(!ampify::ParseAppleArtworkSource("https://x/artwork:3"));
}

TEST_CASE(PlayerQueue_ListNeedsPlayerReadAndWritesNeedPlayerControl) {
    QueueFixture f;
    f.queueHost.queue.complete = true;
    f.queueHost.queue.source = "apple";
    f.queueHost.queue.items.push_back({"7", "Next", "Artist", 1000, ampify::QueueSection::Next});

    auto denied = f.MakeWithQueue("qdenied", "", R"(
        try { Ampify.player.queue.list(); } catch (e) { Ampify.log("list " + e.name); }
        try { Ampify.player.queue.add("1"); } catch (e) { Ampify.log("add " + e.name); }
    )");
    CHECK(denied->Start());
    CHECK(f.Logged("[qdenied] list PermissionDenied"));
    CHECK(f.Logged("[qdenied] add PermissionDenied"));
    CHECK(f.queueHost.added.empty());

    auto reader = f.MakeWithQueue("qread", R"("player.read")", R"(
        const q = Ampify.player.queue.list();
        Ampify.log("queue " + q.available + " " + q.complete + " " + q.items.length + " " + q.items[0].title + " " +
                q.items[0].section);
    )");
    CHECK(reader->Start());
    CHECK(f.Logged("[qread] queue true true 1 Next next"));

    auto writer = f.MakeWithQueue("qwrite", R"("player.control")", R"(
        Ampify.log("add " + Ampify.player.queue.add("1440833098", { position: "next" }));
        Ampify.log("add2 " + Ampify.player.queue.add(12));
        Ampify.log("add3 " + Ampify.player.queue.add("CE79C44B65F9D11F", { position: "next", library: true }));
        try { Ampify.player.queue.add("12", { library: true }); } catch (e) { Ampify.log("notlibrary " + e.name); }
        Ampify.log("remove " + Ampify.player.queue.remove("7"));
        try { Ampify.player.queue.add("x", { position: "first" }); } catch (e) { Ampify.log("pos " + e.name); }
        try { Ampify.player.queue.add(); } catch (e) { Ampify.log("noid " + e.name); }
        try { Ampify.player.queue.remove("a b"); } catch (e) { Ampify.log("badid " + e.name); }
        Ampify.log("move " + Ampify.player.queue.move("9", "7"));
        try { Ampify.player.queue.move("9"); } catch (e) { Ampify.log("nobefore " + e.name); }
    )");
    CHECK(writer->Start());
    CHECK(f.Logged("[qwrite] add true"));
    CHECK(f.Logged("[qwrite] add2 true"));
    CHECK(f.Logged("[qwrite] remove true"));
    CHECK(f.Logged("[qwrite] pos RangeError"));
    CHECK(f.Logged("[qwrite] noid TypeError"));
    CHECK(f.Logged("[qwrite] badid TypeError"));
    CHECK(f.Logged("[qwrite] add3 true") && f.Logged("[qwrite] notlibrary TypeError"));
    CHECK(f.queueHost.added.size() == 3);
    CHECK(f.queueHost.added[0] == "1440833098|next");
    CHECK(f.queueHost.added[1] == "12|last");
    CHECK(f.queueHost.added[2] == "DBID:0x0-PID:0xce79c44b65f9d11f-PPID:0x0-PIPID:0x0-IKIND:eSong|next");
    CHECK(f.queueHost.removed.size() == 1 && f.queueHost.removed[0] == "7");
    CHECK(f.Logged("[qwrite] move true"));
    CHECK(f.Logged("[qwrite] nobefore TypeError"));
    CHECK((f.queueHost.moved == std::vector<std::string>{"9<7"}));
}

TEST_CASE(Player_TheSpeedNeedsControlAndStaysBetweenHalfAndDouble) {
    Fixture f;
    auto denied = f.Make("noslow", R"("player.read")", R"(
        Ampify.log("rate " + Ampify.player.rate());
        try { Ampify.player.setRate(1.5); } catch (e) { Ampify.log("set " + e.name); })");
    CHECK(denied->Start());
    CHECK(f.Logged("[noslow] rate 1"));
    CHECK(f.Logged("[noslow] set PermissionDenied"));
    auto speed = f.Make("speed", R"("player.control")", R"(
        try { Ampify.player.setRate(3); } catch (e) { Ampify.log("fast " + e.name); }
        try { Ampify.player.setRate("x"); } catch (e) { Ampify.log("text " + e.name); }
        Ampify.log("set " + Ampify.player.setRate(1.25));)");
    CHECK(speed->Start());
    CHECK(f.Logged("[speed] fast RangeError"));
    CHECK(f.Logged("[speed] text RangeError"));
    CHECK(f.Logged("[speed] set false"));  // a host without the speed says no
}

// { preservesPitch: false } lets the pitch follow the speed, asked before the speed; left out, the last choice stays.
TEST_CASE(Player_ThePitchFollowsTheSpeedOnlyWhenAsked) {
    RateFixture f;
    auto element = f.MakeWithRate("pitch", R"("player.control", "player.read")", R"(
        Ampify.log("keeps " + Ampify.player.preservesPitch());
        Ampify.log("set " + Ampify.player.setRate(1.25, { preservesPitch: false }));
        Ampify.log("keeps " + Ampify.player.preservesPitch());
        Ampify.player.setRate(1.5);
        try { Ampify.player.setRate(1.5, "fast"); } catch (e) { Ampify.log("options " + e.name); })");
    CHECK(element->Start());
    CHECK(f.Logged("[pitch] keeps true"));
    CHECK(f.Logged("[pitch] set true"));
    CHECK(f.Logged("[pitch] keeps false"));
    CHECK(f.Logged("[pitch] options TypeError"));
    CHECK(f.rateHost.asked == std::vector<std::string>({"follow", "rate 1.25", "rate 1.50"}));
    auto reader = f.MakeWithRate("ears", R"("player.read")", R"(
        Ampify.log("keeps " + Ampify.player.preservesPitch());
        try { Ampify.player.setRate(1, { preservesPitch: true }); } catch (e) { Ampify.log("set " + e.name); })");
    CHECK(reader->Start());
    CHECK(f.Logged("[ears] keeps false"));
    CHECK(f.Logged("[ears] set PermissionDenied"));
}

TEST_CASE(PlayerQueue_ARefusalIsFalseWithItsReasonInTheJournal) {
    QueueFixture f;
    f.queueHost.accept = false;
    auto element = f.MakeWithQueue("qno", R"("player.control")", R"(Ampify.log("add " + Ampify.player.queue.add("1"));)");
    CHECK(element->Start());
    CHECK(f.Logged("[qno] add false"));
    CHECK(f.Logged("[qno] queue.add refused: not now"));
}

TEST_CASE(PlayerQueue_AHostWithoutAQueueAnswersNotAvailable) {
    Fixture f;
    auto element = f.Make("qnone", R"("player.read", "player.control")", R"(
        const q = Ampify.player.queue.list();
        Ampify.log("queue " + q.available + " " + q.items.length);
        Ampify.log("add " + Ampify.player.queue.add("1"));
    )");
    CHECK(element->Start());
    CHECK(f.Logged("[qnone] queue false 0"));
    CHECK(f.Logged("[qnone] add false"));
    CHECK(f.Logged("no queue in this process"));
}

TEST_CASE(PlayerModel_ToggleNeedsOnlyPlayerControlAndFollowsTheState) {
    Fixture f;
    f.host.player.playing = true;
    auto element = f.Make("toggle", R"("player.control")", R"(Ampify.player.toggle();)");
    CHECK(element->Start());
    CHECK(f.host.commands.size() == 1 && f.host.commands[0] == ampify::PlayerCommand::Pause);
    f.host.player.playing = false;
    auto again = f.Make("toggle2", R"("player.control")", R"(Ampify.player.toggle();)");
    CHECK(again->Start());
    CHECK(f.host.commands.size() == 2 && f.host.commands[1] == ampify::PlayerCommand::Play);
}

TEST_CASE(PlayerModel_StateCarriesTheSourceAndTheQueueEntry) {
    Fixture f;
    f.host.player = ampify::SnapshotFromAmp(Reading(), ampify::AmpTimeUnit::Ticks100ns);
    auto element = f.Make("source", R"("player.read")", R"(
        const s = Ampify.player.state();
        Ampify.log("state " + s.source + " " + s.track.queueItemId + " " + s.track.atmos + " " + s.positionMs);
    )");
    CHECK(element->Start());
    CHECK(f.Logged("[source] state apple 42 true 60000"));
}

// A song still loading, or a stream that never starts, is "playing" for Apple with its position at 0: the karaoke
// must not run ahead of a song nobody hears.
TEST_CASE(PositionClock_NeverInventsTimeWhileApplesPositionStays) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 0, 200000, 1000) == 0);
    CHECK(clock.Next("a", true, 0, 200000, 9000) == 0);
    CHECK(!clock.Moving(9000));
}

// Apple moves its position about once a second: in between, the clock counts on from the last change.
TEST_CASE(PositionClock_MovesOnBetweenApplesUpdates) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 30000, 200000, 1000) == 30000);
    CHECK(clock.Next("a", true, 30000, 200000, 1500) == 30500);
    CHECK(clock.Moving(1500));
    CHECK(clock.Next("a", true, 31000, 200000, 2030) == 31028);  // read 30 ms late: the count goes on, 2 ms given back
    CHECK(clock.Next("b", true, 0, 200000, 3000) == 0);         // a new song starts at 0
    CHECK(clock.Next("b", true, 1990, 2000, 4000) == 1990);
    CHECK(clock.Next("b", true, 1990, 2000, 4800) == 2000);     // never past the song's end
}

// Apple's value is read up to a read late (every 250 ms), and the delay drifts as the two rhythms slide past each
// other: taken as is, the clock would step back by up to a read at each slide (issue #5, the lyrics fill jumping
// back). A value behind the count by less than a late read is the count read late: the count goes on.
TEST_CASE(PositionClock_NeverStepsBackForAValueReadLate) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 30000, 200000, 1000) == 30000);  // read on time
    const int64_t late = clock.Next("a", true, 31000, 200000, 2240);  // the next second, read 240 ms late
    CHECK(late <= 31240);
    CHECK(late >= 31230);  // at most a few ms given back
    CHECK(clock.Next("a", true, 32000, 200000, 3020) > late);
    CHECK(clock.Next("a", true, 33000, 200000, 4000) >= 33000);  // on time again: on the song
}

// At another speed (Ampify.player.setRate) the song moves on that much faster or slower between Apple's updates: counted
// at 1, the lyrics fill fell behind for a second, then jumped.
TEST_CASE(PositionClock_CountsAtThePlayersSpeed) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 30000, 200000, 1000, 1.25) == 30000);
    CHECK(clock.Next("a", true, 30000, 200000, 1800, 1.25) == 31000);
    CHECK(clock.Next("a", true, 31250, 200000, 2000, 1.25) == 31250);  // Apple's next second: where the count is
    CHECK(clock.Next("a", true, 31250, 200000, 2400, 1.25) == 31750);
    ampify::PositionClock slow;
    CHECK(slow.Next("a", true, 30000, 200000, 1000, 0.5) == 30000);
    CHECK(slow.Next("a", true, 30000, 200000, 2000, 0.5) == 30500);
}

TEST_CASE(PositionClock_FollowsAJumpBackFurtherThanALateRead) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 30000, 200000, 1000) == 30000);
    CHECK(clock.Next("a", true, 29000, 200000, 2000) == 29000);  // moved back by a second in Apple Music
    CHECK(clock.Next("a", true, 29500, 200000, 3000) == 29500);  // half a second back: a jump too, not a late read
}

TEST_CASE(PositionClock_StopsWhenApplesPositionStallsOrPauses) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 30000, 200000, 1000) == 30000);
    CHECK(clock.Next("a", true, 30000, 200000, 5000) == 30000);  // buffering: Apple's value no longer moves
    CHECK(!clock.Moving(5000));
    CHECK(clock.Next("a", true, 31000, 200000, 6000) == 31000);  // it moves again
    CHECK(clock.Next("a", false, 31000, 200000, 6500) == 31500); // paused: what was counted is kept
    CHECK(!clock.Moving(6500));
    CHECK(clock.Next("a", false, 31000, 200000, 9000) == 31500);
}

TEST_CASE(PositionClock_FollowsASeekAndApplesLyricsLine) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 30000, 200000, 1000) == 30000);
    clock.Seeked(90000, 1200);
    CHECK(clock.Next("a", true, 30000, 200000, 2200) == 91000);  // Apple's value from before the seek is old news
    CHECK(clock.Next("a", true, 91500, 200000, 2500) == 91500);
    // Without Apple's position, the line its lyrics view lights up proves the song moves: counted on from there.
    ampify::PositionClock lines;
    CHECK(lines.Next("a", true, 0, 200000, 1000) == 0);
    lines.Seeked(12000, 2000);
    CHECK(lines.Next("a", true, 0, 200000, 6000) == 16000);
    CHECK(lines.Moving(6000));
}

TEST_CASE(CatalogLookupAddress_TakesDigitsAndATwoLetterStorefront) {
    CHECK(ampify::CatalogLookupAddress("1440818588", "FR") == "https://itunes.apple.com/lookup?id=1440818588&country=FR");
    CHECK(ampify::CatalogLookupAddress("", "FR").empty());
    CHECK(ampify::CatalogLookupAddress("12a", "FR").empty());
    CHECK(ampify::CatalogLookupAddress("12", "FRA").empty());
    CHECK(ampify::CatalogLookupAddress("12", "F&").empty());
}

TEST_CASE(CatalogCoverSize_ReadsTheSizeAnAddressAsksFor) {
    // An editorial playlist's cover asked 270 wide and 360 high: a portrait padded with white.
    std::optional<ampify::CoverSize> portrait =
        ampify::CatalogCoverSize("https://is1-ssl.mzstatic.com/image/thumb/Features/v4/aa/270x360bb.jpg");
    CHECK(portrait && portrait->width == 270 && portrait->height == 360);
    CHECK(!ampify::CatalogCoverSize("https://example.com/a/270x360bb.jpg"));
    CHECK(!ampify::CatalogCoverSize("https://is1.mzstatic.com/a/cover.jpg"));
    CHECK(!ampify::CatalogCoverSize("https://is1.mzstatic.com/a/99999999999x360bb.jpg"));  // too long for an int
}

TEST_CASE(CatalogCoverAddress_AsksTheSizeShownOfAppleImages) {
    const std::string thumb = "https://is1-ssl.mzstatic.com/image/thumb/Music116/v4/aa/bb/source/100x100bb.jpg";
    CHECK(ampify::CatalogCoverAddress(thumb, 800) ==
          "https://is1-ssl.mzstatic.com/image/thumb/Music116/v4/aa/bb/source/800x800bb.jpg");
    CHECK(ampify::CatalogCoverAddress(thumb, 1001).find("/1100x1100bb.jpg") != std::string::npos);
    CHECK(ampify::CatalogCoverAddress(thumb, 100).find("/600x600bb.jpg") != std::string::npos);    // never under the cache
    CHECK(ampify::CatalogCoverAddress(thumb, 9000).find("/3000x3000bb.jpg") != std::string::npos);
    CHECK(ampify::CatalogCoverAddress("https://example.com/a/100x100bb.jpg", 800).empty());      // not Apple's images
    CHECK(ampify::CatalogCoverAddress("http://is1.mzstatic.com/a/100x100bb.jpg", 800).empty());
    CHECK(ampify::CatalogCoverAddress("https://is1.mzstatic.com/a/cover.jpg", 800).empty());     // no size to change
    // A host that only ends with Apple's name: what comes before #, ? or @ is another server.
    CHECK(ampify::CatalogCoverAddress("https://evil.com#.mzstatic.com/a/100x100bb.jpg", 800).empty());
    CHECK(ampify::CatalogCoverAddress("https://evil.com?.mzstatic.com/a/100x100bb.jpg", 800).empty());
    CHECK(ampify::CatalogCoverAddress("https://u@x.mzstatic.com/a/100x100bb.jpg", 800).empty());
    CHECK(ampify::CatalogCoverAddress("https://evil.com:443.mzstatic.com/a/100x100bb.jpg", 800).empty());
}

// A pause is not time played: the clock starts again from where it stopped, however long the pause lasted.
TEST_CASE(PositionClock_ResumesWhereThePauseLeftIt) {
    ampify::PositionClock clock;
    CHECK(clock.Next("a", true, 0, 200000, 1000) == 0);
    clock.Seeked(12000, 2000);
    CHECK(clock.Next("a", true, 0, 200000, 3000) == 13000);
    CHECK(clock.Next("a", false, 0, 200000, 3500) == 13500);
    CHECK(clock.Next("a", true, 0, 200000, 33500) == 13500);
    CHECK(clock.Next("a", true, 0, 200000, 34000) == 14000);
}

// The same song played again from the queue is another entry; nothing loaded has no key.
TEST_CASE(TrackKey_IsTheSongAndItsQueueEntry) {
    ampify::PlayerSnapshot snapshot;
    CHECK(ampify::TrackKey(snapshot).empty());
    snapshot.track = ampify::TrackInfo{};
    snapshot.track->id = "t-1";
    snapshot.track->queueItemId = "7";
    const std::string first = ampify::TrackKey(snapshot);
    snapshot.track->variantId = "dolby-atmos";
    CHECK(ampify::TrackKey(snapshot) == first);
    snapshot.track->queueItemId = "8";
    CHECK(ampify::TrackKey(snapshot) != first);
}

TEST_CASE(ExtrapolatePosition_MovesOnOnlyForwardAndWhileMoving) {
    CHECK(ampify::ExtrapolatePosition(1000, 50, 300, true) == 1250);
    CHECK(ampify::ExtrapolatePosition(1000, 50, 300, false) == 1000);
    CHECK(ampify::ExtrapolatePosition(1000, 300, 50, true) == 1000);
    CHECK(ampify::TicksToMs(ampify::MsToTicks(1234)) == 1234);
}

// Apple's item without an artist takes the media session's "Artist — Album" of the same title, its id unchanged.
TEST_CASE(FillArtistAlbumFromSmtc_FillsOnlyAnEmptyArtistOfTheSameTrack) {
    ampify::SmtcReading smtc;
    smtc.title = "Song";
    smtc.artist = "Artist \xE2\x80\x94 Album";
    ampify::TrackInfo track;
    track.title = "Song";
    track.id = "t-x";
    ampify::FillArtistAlbumFromSmtc(track, smtc);
    CHECK(track.artist == "Artist" && track.album == "Album" && track.id == "t-x");
    ampify::TrackInfo other;
    other.title = "Other";
    ampify::FillArtistAlbumFromSmtc(other, smtc);
    CHECK(other.artist.empty());
    smtc.artist = "Solo";
    smtc.album = "Record";
    ampify::TrackInfo plain;
    plain.title = "Song";
    ampify::FillArtistAlbumFromSmtc(plain, smtc);
    CHECK(plain.artist == "Solo" && plain.album == "Record");
}

TEST_CASE(SmtcLengthMsOf_NeedsTheSameTitleAndALength) {
    ampify::SmtcReading smtc;
    smtc.title = "Song";
    smtc.startTicks = 10'000'000;
    smtc.endTicks = 2'010'000'000;
    CHECK(ampify::SmtcLengthMsOf(smtc, "Song") == std::optional<int64_t>(200'000));
    CHECK(!ampify::SmtcLengthMsOf(smtc, "Other"));
    smtc.endTicks = smtc.startTicks;
    CHECK(!ampify::SmtcLengthMsOf(smtc, "Song"));
}
