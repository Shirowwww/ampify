#pragma once

// The commands Apple Music's window sends its engine and the answers it gets: each a binary property list written in
// hexadecimal. Read in Apple Music 1.1795; src/win/player/agent_commands.* carries them.

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "../airplay/plist.hpp"

namespace ampify::engine {

struct Command {
    int64_t subsystem = 0;
    int64_t command = 0;
    std::optional<int64_t> library;  // the library's id, which the commands that change the library need
    std::optional<airplay::Plist> parameters;
};

// Every command bears an id of its own: the engine refuses one without.
std::string CommandText(const Command& command, int64_t commandId);

// The property list in an answer; nothing for any other text.
std::optional<airplay::Plist> ReadAnswer(std::string_view answer);
// The engine's error number, 0 when the command was done; nothing when the answer gives none.
std::optional<int64_t> ErrorIn(const airplay::Plist& answer);

// dictionary.a.b, null as soon as one is missing.
const airplay::Plist* Path(const airplay::Plist* dictionary, std::initializer_list<std::string_view> names);
// A text, "" for anything else.
std::string TextOf(const airplay::Plist* value);

}  // namespace ampify::engine
