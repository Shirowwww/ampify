// Playlists: read from the library file, and made and changed through Apple's engine (Ampify.playlists). The engine is
// played here: it keeps the commands it was sent and answers as Apple Music 1.1795 does.

#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "../../src/core/base/text_util.hpp"
#include "../../src/core/library/album_tracks.hpp"
#include "../../src/core/library/musicdb.hpp"
#include "../../src/core/library/playlist_writer.hpp"
#include "../../src/core/player/engine_command.hpp"
#include "../pump.hpp"
#include "../service_host.hpp"
#include "../support.hpp"
#include "../test.hpp"
#include "musicdb_file.hpp"

namespace {

using ampify::PlaylistEntry;
using ampify::airplay::Plist;
using namespace ampify::test::musicdb;

constexpr uint64_t kMine = 0x1111222233334444ull;
constexpr char kMineText[] = "1111222233334444";
const std::string kJpeg = "\xFF\xD8\xFF picture";

std::string Library(const std::string& playlists) {
    const std::vector<std::string> tracks = {
        Track(0xA1, {TextBoma(0x2, u"HUMBLE."), TextBoma(0x4, u"Kendrick Lamar"), TextBoma(0x3, u"DAMN."),
                     NumbersBoma(0, 177000, 1440881684)}),
        Track(0xA2, {TextBoma(0x2, u"My recording")})};
    return Envelope(ZlibStored(Section(1, TrackList(tracks, 2)) + Section(2, playlists)), 0);
}

std::string TwoPlaylists() {
    return PlaylistList({Playlist(5, {TextBoma(0xC8, u"Library"), EntryBoma(1, 0xA1)}, 4),
                         Playlist(6, {TextBoma(0xC8, u"Smart"), Boma(0xCA, 64), EntryBoma(1, 0xA1)}),
                         Playlist(kMine, {TextBoma(0xC8, u"Road trip"), EntryBoma(0xE1, 0xA1), EntryBoma(0xE2, 0xA2),
                                          EntryBoma(0xE3, 0xA1)})});
}

// Apple's engine, as far as playlists go.
struct Engine {
    std::mutex mutex;
    std::vector<Plist> commands;
    int64_t error = 0;

    std::string Answer(const std::string& command) {
        std::lock_guard<std::mutex> lock(mutex);
        commands.push_back(*ampify::engine::ReadAnswer(command));
        // An answer is a property list in hexadecimal as a command is: only the keys differ.
        const Plist answer = Plist::Dict(
            {{"err", Plist::Int(error)},
             {"responseDict", Plist::Dict({{"dbid", Plist::String(ampify::PlaylistLibraryItemId(1, kMine))},
                                           {"preflightToken", Plist::String("token")}})}});
        return Hex(ampify::airplay::EncodePlist(answer));
    }
    int64_t Id(std::size_t index) { return ampify::engine::Path(&commands[index], {"command-id"})->integer; }
    const Plist* Parameter(std::size_t index, const char* name) {
        return ampify::engine::Path(&commands[index], {"command-params", name});
    }

    static std::string Hex(const std::string& bytes) {
        std::string text;
        for (const char character : bytes) {
            char digits[3];
            std::snprintf(digits, sizeof digits, "%02X", static_cast<unsigned char>(character));
            text += digits;
        }
        return text;
    }
};

struct PlaylistFixture : ampify::test::ServiceFixture<> {
    ampify::test::ScratchDir dir{"playlists"};
    Engine engine;

    PlaylistFixture() {
        host.libraryFile = dir / "Library.musicdb";
        host.playlistOwners = dir / "playlists.json";
        host.httpResponse = {200, kJpeg};
        std::ofstream(host.libraryFile, std::ios::binary) << Library(TwoPlaylists());
        host.engine = [this](const std::string& command, std::string&) { return engine.Answer(command); };
    }
    // Runs `script` in an element called `id`, which ends by logging `expected`.
    bool Says(const std::string& id, const std::string& script, const std::string& expected,
              const std::string& permissions = R"("library.read", "library.write")") {
        auto element = Make(id, script, permissions);
        return element->Start() && ampify::test::PumpUntil(*element, [&] { return Logged(expected); });
    }
    void Own(const char* element) {
        std::ofstream(host.playlistOwners, std::ios::binary) << "{\"" << kMineText << "\":\"" << element << "\"}";
    }
};

}  // namespace

TEST_CASE(MusicDb_ReadsTheUsersPlaylistsInOrder) {
    const ampify::MusicDbResult result = ampify::ParseMusicDb(Library(TwoPlaylists()));
    CHECK(result.error.empty() && result.playlistsError.empty());
    CHECK(result.tracks.size() == 2 && result.tracks[0].catalogId == 1440881684 && result.tracks[1].catalogId == 0);
    CHECK(result.playlists.size() == 1);
    if (result.playlists.size() != 1) return;
    const ampify::LibraryPlaylist& playlist = result.playlists[0];
    CHECK(playlist.persistentId == kMine && playlist.name == "Road trip" && playlist.entries.size() == 3);
    CHECK(playlist.entries[0].entryId == 0xE1 && playlist.entries[0].trackId == 0xA1);
    CHECK(playlist.entries[2].entryId == 0xE3 && playlist.entries[2].trackId == 0xA1);
}

TEST_CASE(MusicDb_KeepsTheTracksWhenThePlaylistsAreDamaged) {
    std::string damaged = TwoPlaylists();
    damaged.resize(damaged.size() - 40);
    const ampify::MusicDbResult result = ampify::ParseMusicDb(Library(damaged));
    CHECK(result.error.empty() && result.tracks.size() == 2);
    CHECK(!result.playlistsError.empty() && result.playlists.empty());
}

TEST_CASE(Playlists_SongsGoInRunsWithoutARepeat) {
    using Runs = std::vector<std::vector<std::string>>;
    CHECK(ampify::RunsWithoutRepeats({"1", "2", "1", "3"}, 100) == Runs({{"1", "2"}, {"1", "3"}}));
    CHECK(ampify::RunsWithoutRepeats({"1", "2", "3"}, 2) == Runs({{"1", "2"}, {"3"}}));
    CHECK(ampify::RunsWithoutRepeats({}, 2).empty());
}

TEST_CASE(Playlists_AnEntryReadsBackAsItWasWritten) {
    const std::string text = ampify::PlaylistEntryText({0xE1, 0xA1});
    const auto entry = ampify::ParsePlaylistEntry(text);
    CHECK(text == "00000000000000E1-00000000000000A1");
    CHECK(entry && entry->entryId == 0xE1 && entry->trackId == 0xA1);
    for (const char* wrong : {"", "E1-A1", "00000000000000E1_00000000000000A1", "0000000000000000-00000000000000A1"}) {
        CHECK(!ampify::ParsePlaylistEntry(wrong));
    }
}

TEST_CASE(Playlists_ListsAndReadsWithThePermission) {
    PlaylistFixture f;
    f.Own("reader");
    CHECK(f.Says("reader", R"(
        Ampify.playlists.list().then(async (lists) => {
            const songs = await Ampify.playlists.tracks(lists[0].id);
            const none = await Ampify.playlists.tracks("00000000000000FF");
            Ampify.log([lists.length, lists[0].name, lists[0].count, lists[0].mine, songs.length, songs[0].title,
                        songs[0].catalogId, "<" + songs[1].catalogId + ">", songs[2].entry, none].join(" "));
        });
    )", "1 Road trip 3 true 3 HUMBLE. 1440881684 <> 00000000000000E3-00000000000000A1 ", R"("library.read")"));
    CHECK(f.Says("other", "Ampify.playlists.list().then((lists) => Ampify.log('mine ' + lists[0].mine));", "mine false",
                 R"("library.read")"));
    CHECK(f.Says("denied", R"(
        const denied = (start) => Promise.resolve().then(start).catch((e) => e.name);
        Promise.all([denied(() => Ampify.playlists.list()), denied(() => Ampify.playlists.create({ name: "x" }))])
            .then((names) => Ampify.log(names.join("+")));
    )", "PermissionDenied+PermissionDenied", ""));
}

TEST_CASE(Playlists_MakesOneAndRemembersWhoMadeIt) {
    PlaylistFixture f;
    CHECK(f.Says("maker", R"(
        Ampify.playlists.create({ name: " Road trip ", description: "Summer",
                                  cover: "https://is1-ssl.mzstatic.com/image/thumb/a.jpg" })
            .then((id) => Ampify.playlists.add(id, ["1", "2", "1"]).then(() => Ampify.log("made " + id)));
    )", std::string("made ") + kMineText));
    CHECK(f.engine.commands.size() == 3);
    if (f.engine.commands.size() != 3) return;
    CHECK(f.engine.Id(0) == 1006 && f.engine.Id(1) == 1011 && f.engine.Id(2) == 1011);
    const auto details = ampify::airplay::DecodePlist(f.engine.Parameter(0, "dbprops")->bytes);
    const Plist* properties = details ? details->Find("properties") : nullptr;
    CHECK(properties && ampify::engine::TextOf(properties->Find("4003")) == "Road trip");
    CHECK(properties && properties->Find("4025") && properties->Find("4025")->bytes == kJpeg);
    CHECK(properties && ampify::engine::TextOf(properties->Find("4026")) == R"({ "version":"0.0" })");  // Apple shows the picture
    const auto owners = ampify::ReadWholeFile(f.host.playlistOwners);
    CHECK(owners && owners->find(std::string("\"") + kMineText + "\":\"maker\"") != std::string::npos);
}

TEST_CASE(Playlists_OpensThePageAsked) {
    PlaylistFixture f;
    CHECK(f.Says("opener", R"(
        let refused = "";
        try { Ampify.playlists.open("nothing"); } catch (e) { refused = e.name; }
        Ampify.playlists.open("1111222233334444");
        Ampify.log(refused);
    )", "TypeError"));
    CHECK(f.host.ui.PlaylistPageRequest() == std::pair(std::uint64_t{1}, std::uint64_t{0x1111222233334444}));
}

TEST_CASE(Playlists_OnlyItsMakerMayChangeOne) {
    PlaylistFixture f;
    f.Own("maker");
    const std::string change = std::string(R"(
        const id = "1111222233334444", entry = "00000000000000E1-00000000000000A1";
        const said = (start) => start().then(() => "ok", (e) => e.message);
        (async () => {
            const all = [];
            for (const start of [() => Ampify.playlists.add(id, ["1"]), () => Ampify.playlists.remove(id, [entry]),
                                 () => Ampify.playlists.move(id, [entry], { before: "00000000000000E2-00000000000000A2" }),
                                 () => Ampify.playlists.edit(id, { name: "New" })]) all.push(await said(start));
            Ampify.log(all.every((text) => text === "ok") ? "all done" : all.every((text) => text.includes("made can be")) ? "all refused" : all.join("|"));
        })();
    )");
    CHECK(f.Says("stranger", change, "all refused"));
    CHECK(f.engine.commands.empty());
    CHECK(f.Says("maker", change, "all done"));
    std::vector<int64_t> ids;
    for (std::size_t i = 0; i < f.engine.commands.size(); i++) ids.push_back(f.engine.Id(i));
    CHECK(ids == std::vector<int64_t>({1011, 1022, 1023, 1018, 1000}));
    CHECK(ids.size() == 5 && ampify::engine::TextOf(f.engine.Parameter(2, "preflightToken")) == "token");
}

TEST_CASE(Playlists_ADescriptionAloneLeavesTheName) {
    PlaylistFixture f;
    f.Own("maker");
    CHECK(f.Says("maker", R"(
        Ampify.playlists.edit("1111222233334444", { description: "Summer" })
            .then(() => Ampify.playlists.edit("1111222233334444", { name: "New" })).then(() => Ampify.log("edited"));
    )", "edited"));
    CHECK(f.engine.commands.size() == 2);
    if (f.engine.commands.size() != 2) return;
    const auto changed = [&](std::size_t index) {
        std::vector<int64_t> ids;
        for (const Plist& id : f.engine.Parameter(index, "[dbpropID]")->items) ids.push_back(id.integer);
        return ids;
    };
    CHECK(changed(0) == std::vector<int64_t>({111, 4022}));
    CHECK(changed(1) == std::vector<int64_t>({111, 4003, 4022}));
}

TEST_CASE(Playlists_ADamagedListOfMakersIsNotWrittenOver) {
    PlaylistFixture f;
    const std::string damaged = std::string("{\"") + kMineText + "\":\"mak";
    std::ofstream(f.host.playlistOwners, std::ios::binary) << damaged;
    CHECK(f.Says("maker", R"(
        Ampify.playlists.create({ name: "Mix", cover: "https://is1-ssl.mzstatic.com/a.jpg" })
            .catch((e) => Ampify.log("failed " + e.message));
    )", "failed playlists.create: playlists.json, in the Ampify folder, could not be read"));
    CHECK(f.engine.commands.empty());
    CHECK(ampify::ReadWholeFile(f.host.playlistOwners) == damaged);
}

TEST_CASE(Playlists_AnAppIsNotTheExtensionOfItsName) {
    PlaylistFixture f;
    f.Own("app:maker");
    CHECK(f.Says("maker", "Ampify.playlists.list().then((lists) => Ampify.log('mine ' + lists[0].mine));", "mine false"));
}

TEST_CASE(Playlists_AnAddEndsWithItsElement) {
    PlaylistFixture f;
    f.Own("maker");
    ampify::PlaylistWriter writer(f.host, f.host.libraryFile, "maker", [&] { return f.engine.commands.size() >= 2; });
    const ampify::HttpResponse answer = writer.Add(kMine, std::vector<std::string>(1000, "1"), std::nullopt);
    CHECK(answer.status == 0 && answer.text == "the extension stopped after 2 of 1000 songs");
    CHECK(f.engine.commands.size() == 2);
}

TEST_CASE(Playlists_SaysWhatAppleRefused) {
    PlaylistFixture f;
    f.engine.error = -50;
    CHECK(f.Says("maker", R"(
        Ampify.playlists.create({ name: "Mix", cover: "https://is1-ssl.mzstatic.com/a.jpg" })
            .catch((e) => Ampify.log("failed " + e.name + " " + e.message));
    )", "failed Error playlists.create: Apple refused the change (error -50)"));
    CHECK(!ampify::ReadWholeFile(f.host.playlistOwners));
    f.host.httpResponse = {200, "<html>"};
    CHECK(f.Says("page", R"(
        Ampify.playlists.create({ name: "Mix", cover: "https://is1-ssl.mzstatic.com/a.jpg" })
            .catch((e) => Ampify.log("page " + e.name + " " + e.message));
    )", "page CoverRefused playlists.create: the cover is neither a JPEG nor a PNG"));
}

TEST_CASE(Playlists_RefusesWhatIsNotAPlaylistChange) {
    PlaylistFixture f;
    f.Own("maker");
    CHECK(f.Says("maker", R"(
        const id = "1111222233334444";
        const name = (start) => Promise.resolve().then(start).then(() => "ok", (e) => e.name);
        Promise.all([
            name(() => Ampify.playlists.create({ name: "  ", cover: "https://is1-ssl.mzstatic.com/a.jpg" })),
            name(() => Ampify.playlists.create({ name: "x".repeat(201), cover: "https://is1-ssl.mzstatic.com/a.jpg" })),
            name(() => Ampify.playlists.create({ name: "Mix", cover: "https://example.com/a.jpg" })),
            name(() => Ampify.playlists.add(id, [])), name(() => Ampify.playlists.add(id, ["1a"])),
            name(() => Ampify.playlists.add(id, ["1"], { before: "nonsense" })),
            name(() => Ampify.playlists.remove(id, ["nonsense"])), name(() => Ampify.playlists.edit(id, {})),
        ]).then((names) => Ampify.log(names.join(" ")));
    )", "TypeError RangeError PermissionDenied TypeError TypeError TypeError TypeError TypeError"));
    CHECK(f.engine.commands.empty());
}
