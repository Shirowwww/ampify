#pragma once

// Behind Ampify.playlists: makes playlists in the user's library and changes them, through Apple's own engine. An element
// may only change a playlist it made itself: which element made which is kept in a file of the Ampify folder.
// Each function answers as the other requests do, status 200 and JSON text, or status 0 and the reason. Any thread.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../extensions/host.hpp"
#include "playlist_commands.hpp"

namespace ampify {

struct PlaylistHost {
    static constexpr std::string_view kCapabilityName = "library.playlists";
    virtual ~PlaylistHost() = default;

    // Sends a command to Apple's engine and returns its answer, empty with `failure` when it could not. Any thread but the
    // interface one.
    virtual std::string AskEngine(const std::string& command, std::string& failure) = 0;
    // The file that says which element made which playlist.
    virtual std::filesystem::path PlaylistOwnersFile() = 0;
};

inline constexpr std::size_t kMaxPlaylistName = 200;
inline constexpr std::size_t kMaxPlaylistDescription = 1000;
inline constexpr std::size_t kMaxSongsPerCall = 1000;
inline constexpr std::size_t kSongsPerCommand = 100;
// The status of an answer about a cover that cannot be used: nothing was made.
inline constexpr int kCoverRefused = 422;

// An entry as the elements read and give it back: "<entry's id>-<song's id>", 16 hexadecimal digits each.
std::string PlaylistEntryText(const PlaylistEntry& entry);
std::optional<PlaylistEntry> ParsePlaylistEntry(std::string_view text);

class PlaylistWriter {
public:
    // stopped: asked between two commands, true once the element is stopping and waits for this to end.
    PlaylistWriter(PlaylistHost& host, std::filesystem::path library, std::string elementId,
                   std::function<bool()> stopped = {});

    // {"id": "<persistent id>"}
    HttpResponse Create(const PlaylistDetails& details);
    HttpResponse Edit(uint64_t playlist, const PlaylistDetails& details);
    // Adds the songs in order, repeats included, at the end or before an entry.
    HttpResponse Add(uint64_t playlist, const std::vector<std::string>& catalogIds,
                     const std::optional<PlaylistEntry>& before);
    HttpResponse Move(uint64_t playlist, const std::vector<PlaylistEntry>& entries, const PlaylistEntry& before);
    HttpResponse Remove(uint64_t playlist, const std::vector<PlaylistEntry>& entries);

    // Whether this element made `playlist`.
    bool Made(uint64_t playlist) const;

private:
    // Sends `command`; the answer when the engine says it is done, else nothing with the reason in `failure`.
    std::optional<airplay::Plist> Do(const engine::Command& command, std::string& failure);
    // Why this element may not change `playlist`, "" when it may.
    std::string Refusal(uint64_t playlist) const;

    PlaylistHost& m_host;
    uint64_t m_database;
    std::string m_elementId;
    std::function<bool()> m_stopped;
};

}  // namespace ampify
