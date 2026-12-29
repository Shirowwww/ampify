// Windows only: the covers of the library's songs, read in an artwork.sqlite made here as Apple Music writes its own.
#include <windows.h>
#include <winsqlite/winsqlite3.h>

#include <filesystem>
#include <fstream>

#include "../../src/core/base/text_util.hpp"
#include "../../src/win/system/library_artwork.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

constexpr uint64_t kSong = 0xCE79C44B65F9D11Full;  // over 63 bits: SQLite keeps it as a negative number

bool Write(const fs::path& file, const char* sql) {
    sqlite3* database = nullptr;
    const bool ok = sqlite3_open(ampify::PathToUtf8(file).c_str(), &database) == SQLITE_OK &&
                    sqlite3_exec(database, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    sqlite3_close(database);
    return ok;
}

}  // namespace

TEST_CASE(LibraryArtwork_FindsThePictureOfASong) {
    ampify::test::ScratchDir dir("library-artwork");
    fs::create_directories(dir / "artwork");
    std::ofstream(dir / "artwork" / "A1_sk1.png") << "png";
    std::ofstream(dir / "outside.png") << "png";
    CHECK(Write(dir / "artwork.sqlite", R"(
        CREATE TABLE cache_items (artwork_id TEXT NOT NULL, size_kind INTEGER NOT NULL, extension TEXT, image_hash TEXT,
                                  width INTEGER, height INTEGER, status INTEGER NOT NULL);
        CREATE TABLE item_to_artwork (item_id INTEGER NOT NULL, source_kind INTEGER NOT NULL, remote_id INTEGER, artwork_id TEXT NOT NULL);
        INSERT INTO cache_items VALUES ('A1', 1, 'png', '', 1000, 1000, 1), ('GONE', 1, 'jpeg', '', 600, 600, 1),
                                       ('LATER', 1, 'jpeg', '', 600, 600, 0), ('..\outside', 1, 'png', '', 600, 600, 1);
        INSERT INTO item_to_artwork VALUES (-3568605401601945313, 12, 0, 'A1'), (2, 12, 0, 'GONE'), (3, 12, 0, 'LATER'),
                                           (4, 12, 0, '..\outside');
    )"));
    const fs::path library = dir / "Library.musicdb";
    CHECK(ampify::win::LibraryArtwork(library, kSong) == dir / "artwork" / "A1_sk1.png");
    CHECK(ampify::win::LibraryArtwork(library, 2).empty());  // its file is gone
    CHECK(ampify::win::LibraryArtwork(library, 3).empty());  // not on the disk yet
    CHECK(ampify::win::LibraryArtwork(library, 4).empty());  // never out of the folder
    CHECK(ampify::win::LibraryArtwork(library, 5).empty());  // no such song
    CHECK(ampify::win::LibraryArtwork(dir / "missing" / "Library.musicdb", kSong).empty());
}
