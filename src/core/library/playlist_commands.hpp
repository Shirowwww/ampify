#pragma once

// Commands to Apple's engine that make and change a playlist of the library, as Apple Music's own window sends them
// (format in src/core/player/engine_command.hpp). Read in Apple Music 1.1795.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../player/engine_command.hpp"
#include "musicdb.hpp"

namespace ampify {

struct PlaylistDetails {
    std::optional<std::string> name;
    std::optional<std::string> description;
    std::string cover;  // the bytes of a JPEG or a PNG, which Apple needs to make a playlist
};

engine::Command CreatePlaylistCommand(uint64_t database, const PlaylistDetails& details);
engine::Command EditPlaylistCommand(uint64_t database, uint64_t playlist, const PlaylistDetails& details);

// Adds songs of the catalog at the end, or before an entry. A song named twice in one command is added once.
engine::Command AddSongsCommand(uint64_t database, uint64_t playlist, const std::vector<std::string>& catalogIds,
                                const std::optional<PlaylistEntry>& before);
engine::Command MoveEntriesCommand(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries,
                                   const PlaylistEntry& before);

// Apple removes in two steps: the first answers with a token, which the second gives back.
engine::Command PrepareRemovalCommand(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries);
engine::Command RemoveEntriesCommand(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries,
                                     const airplay::Plist& token);

// Runs of at most `most` songs without a repeat, in order: what one AddSongsCommand each can add.
std::vector<std::vector<std::string>> RunsWithoutRepeats(const std::vector<std::string>& catalogIds, std::size_t most);

}  // namespace ampify
