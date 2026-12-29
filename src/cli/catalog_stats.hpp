#pragma once

// stats.json, published beside the catalog: how often each element was installed, and when it came and last changed.
// Decoration only: without the file, or with a damaged one, everything else of the catalog works the same.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace ampify {

struct ElementStats {
    std::optional<std::int64_t> downloads;
    std::string added;    // "2026-12-29", or empty when not known
    std::string updated;  // the same
};

using CatalogStats = std::map<std::string, ElementStats, std::less<>>;  // by element id

// Reads stats.json. A value that is not what it should be is left out, and the whole file when it is not stats at all.
CatalogStats ParseCatalogStats(std::string_view text);

// The address of stats.json in the folder of the catalog at `catalogUrl`.
std::string StatsUrlBeside(std::string_view catalogUrl);

}  // namespace ampify
