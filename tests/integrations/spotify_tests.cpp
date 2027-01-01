// Ampify.spotify: what reaches the command line of Spotify, and what comes back of its answers.

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../../src/core/natives/spotify.hpp"
#include "../pump.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

using ampify::SpotifyArguments;
using Arguments = std::vector<std::string>;

const std::string kTrack = "spotify:track:7KXjTSCq5nL1LoYtL7XAwS";

struct FakeSpotify : ampify::SpotifyHost {
    std::map<std::string, std::string> answers;  // the first argument → what Spotify writes
    std::vector<std::string> asked;
    std::vector<std::string> forgotten;

    void RunSpotify(const std::string&, Arguments arguments, Done done) override {
        std::string line;
        for (const std::string& argument : arguments) line += (line.empty() ? "" : " ") + argument;
        asked.push_back(line);
        const auto answer = answers.find(arguments.front());
        done(answer == answers.end() ? 1 : 0, answer == answers.end() ? "" : answer->second);
    }
    void MuteSpotify(const std::string&, bool muted, Done done) override {
        asked.push_back(muted ? "silent" : "heard");
        done(0, "");
    }
    void Forget(const std::string& owner) override { forgotten.push_back(owner); }
};

struct SpotifyFixture : ampify::test::ElementFixture<> {
    FakeSpotify spotify;
    SpotifyFixture() { host.spotify = &spotify; }

    auto Make(const std::string& main, const std::string& permissions = "\"spotify.control\"") {
        return ElementFixture<>::Make({.id = "follower", .permissions = permissions}, main);
    }
    // Runs `main`, which ends by logging "end ...", and gives that line.
    bool Ends(const std::string& main, const std::string& line, const std::string& permissions = "\"spotify.control\"") {
        auto element = Make(main, permissions);
        if (!element->Start()) return false;
        ampify::test::PumpUntil(*element, [&] { return Logged("[follower] end"); });
        element->Stop();
        return Logged("[follower] end " + line);
    }
};

}  // namespace

TEST_CASE(SpotifyArguments_KnowsItsActionsOnly) {
    CHECK(SpotifyArguments("play", kTrack) == Arguments({"play", kTrack}));
    CHECK(SpotifyArguments("seek", "61000") == Arguments({"seek", "61000"}));
    CHECK(SpotifyArguments("pause", "") == Arguments({"pause"}));
    CHECK(SpotifyArguments("devices", "") == Arguments({"devices", "list", "--format", "json"}));
    CHECK(SpotifyArguments("search", "HUMBLE. Kendrick Lamar") ==
          Arguments({"search", "HUMBLE. Kendrick Lamar", "--type", "track", "--limit", "10", "--format", "json"}));
    CHECK(SpotifyArguments("lookup", kTrack + " " + kTrack) ==
          Arguments({"lookup", kTrack, kTrack, "--fields", "duration,content_ratings", "--format", "json"}));

    for (const char* action : {"volume", "history", "taste", "library", "playlist", "open", "play --device x", ""}) {
        CHECK(!SpotifyArguments(action, ""));
    }
}

TEST_CASE(SpotifyArguments_RefusesWhatIsNotAnArgumentOfTheAction) {
    CHECK(!SpotifyArguments("play", ""));
    CHECK(!SpotifyArguments("play", "--device"));
    CHECK(!SpotifyArguments("play", "spotify:album:4eLPsYPBmXABThSJ821sqY"));
    CHECK(!SpotifyArguments("play", kTrack + "x"));
    CHECK(!SpotifyArguments("play", "spotify:track:7KXjTSCq5nL1LoYtL7XAw\""));
    for (const char* ms : {"", "-1", "1.5", "12 ", "--relative", "86400001", "99999999999999999999"}) {
        CHECK(!SpotifyArguments("seek", ms));
    }
    CHECK(!SpotifyArguments("search", ""));
    CHECK(!SpotifyArguments("search", "--limit"));
    CHECK(!SpotifyArguments("search", "a\nb"));
    CHECK(!SpotifyArguments("search", std::string(301, 'a')));
    CHECK(!SpotifyArguments("lookup", ""));
    CHECK(!SpotifyArguments("lookup", kTrack + "  " + kTrack));
    std::string eleven = kTrack;
    for (int i = 0; i < 10; i++) eleven += " " + kTrack;
    CHECK(!SpotifyArguments("lookup", eleven));
    CHECK(!SpotifyArguments("pause", "now"));
}

TEST_CASE(Spotify_StateSaysWhoMayPlayAndNothingOfTheAccount) {
    SpotifyFixture f;
    f.spotify.answers = {
        {"status", R"({"running":true,"logged_in":true})"},
        {"me", R"({"username":"someone","display_name":"Someone","country":"US","product":"premium"})"},
        {"devices", R"({"active_device_id":"b","devices":[{"device_id":"a","is_self":true,"is_active":false},
                       {"device_id":"b","name":"Phone","is_self":false,"is_active":true}]})"},
    };
    CHECK(f.Ends("Ampify.spotify.state().then((s) => Ampify.log('end ' + JSON.stringify(s)));",
                 R"({"running":true,"signedIn":true,"premium":true,"elsewhere":true})"));
    CHECK(f.spotify.forgotten == Arguments({"follower"}));
}

TEST_CASE(Spotify_StateOfAClosedSpotifyAsksNothingMore) {
    SpotifyFixture f;  // every command fails, as when Spotify is closed
    CHECK(f.Ends("Ampify.spotify.state().then((s) => Ampify.log('end ' + s.running + s.premium));", "falsefalse"));
    CHECK(f.spotify.asked == Arguments({"status --format json"}));
}

TEST_CASE(Spotify_SearchGivesTheSongsInFull) {
    SpotifyFixture f;
    f.spotify.answers = {
        {"search", R"({"artists":[],"tracks":[{"uri":"spotify:track:7KXjTSCq5nL1LoYtL7XAwS","name":"HUMBLE."},{"uri":"spotify:local:x"}]})"},
        {"lookup", R"({"entities":[{"uri":"spotify:track:7KXjTSCq5nL1LoYtL7XAwS","name":"HUMBLE.","parent":{"name":"DAMN."},
                       "contributors":[{"name":"Kendrick Lamar"}],"metadata":[{"field":"duration","value":"177000"},
                       {"field":"content_ratings","value":"CONTENT_RATING_EXPLICIT"}]}]})"},
    };
    CHECK(f.Ends("Ampify.spotify.search('-- HUMBLE.\\nKendrick').then((found) => Ampify.log('end ' + JSON.stringify(found)));",
                 R"([{"uri":"spotify:track:7KXjTSCq5nL1LoYtL7XAwS","title":"HUMBLE.","artists":["Kendrick Lamar"],"album":"DAMN.",)"
                 R"("durationMs":177000,"explicit":true}])"));
    CHECK(f.spotify.asked.size() == 2 && f.spotify.asked[0] == "search HUMBLE. Kendrick --type track --limit 10 --format json");
}

TEST_CASE(Spotify_ActionsSayWhetherTheyWorked) {
    SpotifyFixture f;
    f.spotify.answers = {{"play", ""}, {"seek", ""}};
    CHECK(f.Ends(R"JS((async () => {
        const uri = "spotify:track:7KXjTSCq5nL1LoYtL7XAwS";
        const did = [await Ampify.spotify.mute(true), await Ampify.spotify.play(uri), await Ampify.spotify.seek(1500.4), await Ampify.spotify.pause()];
        const refused = await Ampify.spotify.play("spotify:album:x").catch((error) => error.name);
        Ampify.log("end " + did.join() + " " + refused);
    })();)JS", "true,true,true,false TypeError"));
    CHECK(f.spotify.asked == Arguments({"silent", "play " + kTrack, "seek 1500", "pause"}));
}

TEST_CASE(Spotify_IsLetGoWhenTheElementFailsToStart) {
    SpotifyFixture f;
    auto element = f.Make("Ampify.spotify.mute(true); throw new Error('no');");
    CHECK(!element->Start());
    CHECK(f.spotify.forgotten == Arguments({"follower"}));
}

TEST_CASE(Spotify_NeedsItsPermission) {
    SpotifyFixture f;
    CHECK(f.Ends("Ampify.spotify.pause().catch((error) => Ampify.log('end ' + error.name));", "PermissionDenied", "\"storage\""));
    CHECK(f.spotify.asked.empty());
}
