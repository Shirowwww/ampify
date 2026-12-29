#pragma once

// The covers Apple Music keeps beside its library file, those of the user's own files included: artwork.sqlite says
// which picture of the folder artwork a song wears, by its persistent id.

#include <cstdint>
#include <filesystem>

namespace ampify::win {

// The picture of the song `persistentId` of the library file `library`, empty when Apple Music has none. Any thread.
std::filesystem::path LibraryArtwork(const std::filesystem::path& library, uint64_t persistentId);

}  // namespace ampify::win
