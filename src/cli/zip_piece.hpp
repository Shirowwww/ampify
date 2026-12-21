#pragma once

// One file of a zip fetched alone by byte range, from its local header to the end of its compressed data (Sing's
// NVIDIA engines, src/core/kit/sing_pack.hpp). A zip reader also wants a central directory and an end record:
// CloseZipPiece appends both, made from the local header, so that the piece becomes a zip of that one file.

#include <filesystem>
#include <string>

namespace ampify::cli {

// Empty on success, else why the piece is refused: no local header, sizes that do not fill the piece exactly, sizes
// kept in a data descriptor, an entry name that would leave the folder it is extracted to. `entry` receives the
// file's name in the archive.
std::string CloseZipPiece(const std::filesystem::path& piece, std::string& entry);

}  // namespace ampify::cli
