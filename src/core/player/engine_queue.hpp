#pragma once

// What Apple Music's window and its engine say to each other about the queue: the commands and their answers, each a
// binary property list written in hexadecimal. Read in Apple Music 1.1795; src/win/player/agent_commands.* carries them.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "player_model.hpp"
#include "player_queue.hpp"

namespace ampify {

// Every command bears an id of its own: the engine refuses one without.

// "Play Next" or "Add to Queue" for a song of the catalog. The engine looks up its title and its cover by itself, after
// its answer: the entry joins the queue a moment later, or never when the catalog has no such song.
std::string QueueSongCommand(const std::string& catalogId, QueuePosition position, int64_t commandId);
// The same for a song of the library, one's own files included; `itemId` is Apple's id for it (SongLibraryItemId).
std::string QueueLibrarySongCommand(const std::string& itemId, QueuePosition position, int64_t commandId);
// The whole queue, which the engine knows even before the window's queue panel first opens.
std::string ReadQueueCommand(int64_t commandId);

bool IsCommandDone(std::string_view answer);
// The entries in the answer to ReadQueueCommand, in Apple's order; nothing for any other text.
std::optional<std::vector<AmpQueueEntry>> QueueInAnswer(std::string_view answer);

}  // namespace ampify
