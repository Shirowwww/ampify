#pragma once

// Capability of the module library (src/core/natives/library.cpp): where Apple Music keeps the user's library file.

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "../extensions/host.hpp"

namespace ampify {

struct LibraryHost {
    static constexpr std::string_view kCapabilityName = "library.file";
    virtual ~LibraryHost() = default;

    // The Library.musicdb file of the user's Apple Music library, which may not exist. JavaScript thread.
    virtual std::filesystem::path LibraryFile() = 0;
    // The picture Apple Music keeps for the song `persistentId` of that library, empty when it has none. Any thread.
    virtual std::filesystem::path ArtworkFile(uint64_t persistentId) = 0;
};

// Whether `address` is a cover Ampify.library.artwork gave: a file of the folder Apple Music keeps them in, never one
// from elsewhere. Any thread.
bool IsLibraryArtwork(Host& host, const std::string& address);

}  // namespace ampify
