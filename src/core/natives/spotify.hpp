#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

// Drives the Spotify app of this PC for Ampify.spotify, through the command line Spotify installs beside it. Offered by the
// Windows host in the interface process, absent elsewhere.
struct SpotifyHost {
    static constexpr std::string_view kCapabilityName = "spotify.control";
    using Done = std::function<void(int code, const std::string& out)>;

    virtual ~SpotifyHost() = default;

    // Runs one command after the other on a thread of its own, and calls `done` from it, unless Forget(owner) ran first.
    // Code -1: Spotify has no command line here, or it did not answer in time.
    virtual void RunSpotify(const std::string& owner, std::vector<std::string> arguments, Done done) = 0;

    // Silences Spotify in the volume mixer of Windows, or gives its sound back: at once when Spotify has a sound there, else
    // as soon as it has one. `done` gets code 0 then, 1 when another call took its place.
    virtual void MuteSpotify(const std::string& owner, bool muted, Done done) = 0;

    // The element is stopping: none of its `done` runs once this returns. Spotify is paused and heard again if it was silenced.
    virtual void Forget(const std::string& owner) = 0;
};

// The command line of one of the actions of Ampify.spotify, or nothing when the action or its argument is not one of them:
// what an element writes never reaches Spotify otherwise.
std::optional<std::vector<std::string>> SpotifyArguments(std::string_view action, std::string_view argument);

}  // namespace ampify
