#pragma once

// What Ampify updated by itself lately, for the Marketplace's Installed tab: cache\own-updates.txt, one line for each
// element, "<seconds since 1970> <id> <version>". Updates a person asked for are not in it.

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "kit.hpp"

namespace ampify {

struct OwnUpdate {
    std::int64_t at = 0;  // seconds since 1970
    std::string id;
    std::string version;
};

// The updates of the last seven days, the newest first. A line that cannot be read is passed over.
std::vector<OwnUpdate> ParseOwnUpdates(std::string_view text, std::int64_t now);
std::vector<OwnUpdate> ReadOwnUpdates(const KitLayout& kit, std::int64_t now);

// Adds one, in place of an earlier one of the same element. False, with the reason, when it could not be written.
bool NoteOwnUpdate(const KitLayout& kit, const OwnUpdate& update, std::string& error);

}  // namespace ampify
