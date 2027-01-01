#pragma once

// The tracks and playlists of Apple Music's library file, Library.musicdb, with the listening statistics Apple keeps there. The
// format is the one of Music.app on macOS, which Apple does not document; the layout read here, checked on a real
// Windows library (Apple Music 1.7.0.155), is the one read below. The file is untrusted
// input: every size is bounded, and a damaged or unknown file gives an error, never a partial read.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

struct LibraryTrack {
    uint64_t persistentId = 0;
    std::string title;
    std::string artist;
    std::string album;
    std::string albumArtist;  // empty when the file does not say, as for the fields below
    std::string genre;
    std::string composer;
    uint32_t year = 0;
    uint32_t trackNumber = 0;  // 0 when the file does not say
    uint32_t discNumber = 0;   // 0 when the file does not say
    uint64_t albumId = 0;      // the persistent id of the track's album, 0 for none
    uint64_t catalogId = 0;    // Apple's id for the song in its catalog, 0 for one's own files
    uint32_t playCount = 0;
    uint32_t skipCount = 0;
    int64_t lastPlayedMs = 0;  // Unix time in milliseconds; 0 when never played
    int64_t dateAddedMs = 0;   // 0 when the file does not say
    uint32_t durationMs = 0;   // 0 when the file does not say
};

struct PlaylistEntry {
    uint64_t entryId = 0;  // names this place in the playlist, for a song may be there twice
    uint64_t trackId = 0;  // the persistent id of the song
};

// A playlist the user made or added. Apple's own lists ("Music", "Genius"...) and the smart playlists are left out.
struct LibraryPlaylist {
    uint64_t persistentId = 0;
    std::string name;
    std::vector<PlaylistEntry> entries;  // in the order of the playlist
};

struct MusicDbResult {
    std::vector<LibraryTrack> tracks;
    std::vector<LibraryPlaylist> playlists;
    std::string playlistsError;  // empty when they were read: the tracks do not depend on it
    std::string error;  // empty when the file was read
};

// Bounds. A library of 2 000 tracks is a 1.5 MB file that decodes to 6 MB.
// Room for 100,000 songs, the most Apple Music keeps: a song takes about 800 bytes of the file and 3 KB once inflated.
inline constexpr size_t kMaxMusicDbFileBytes = 160u << 20;
inline constexpr size_t kMaxMusicDbPlainBytes = 512u << 20;
inline constexpr size_t kMaxLibraryTracks = 200000;
inline constexpr size_t kMaxLibraryPlaylists = 20000;
inline constexpr size_t kMaxLibraryTextBytes = 4096;  // a longer title, artist or album is cut

// Reads the whole file at `file`.
MusicDbResult ReadMusicDb(const std::filesystem::path& file);

// The id of the library itself, at the head of `file`; 0 when it cannot be read. With a song's persistent id, it makes
// the id Apple gives a song of the library (SongLibraryItemId, album_tracks.hpp).
uint64_t LibraryDatabaseId(const std::filesystem::path& file);

// The tracks of the bytes of a Library.musicdb file.
MusicDbResult ParseMusicDb(std::string_view file);

// Apple's dates count seconds since 1904-01-01 in local wall-clock time. 0 stays 0.
int64_t MacLocalTimeToUnixMs(uint32_t macSeconds);

// AES-128-ECB with the library's key over `length` bytes (a multiple of 16), in place. Encrypting serves the tests
// only. False with `error` set when the system cannot do it (only Windows can, through BCrypt).
bool ApplyMusicDbCipher(char* data, size_t length, bool decrypt, std::string* error);

}  // namespace ampify
