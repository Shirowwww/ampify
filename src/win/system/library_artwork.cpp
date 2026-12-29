#include "library_artwork.hpp"

#include <windows.h>
#include <winsqlite/winsqlite3.h>

#include <memory>
#include <string>
#include <system_error>

#include "../../core/base/text_util.hpp"

namespace ampify::win {

namespace {

namespace fs = std::filesystem;

constexpr int kBusyMs = 500;  // Apple Music may be writing
// Status 1: the picture is on the disk. A picture is <artwork_id>_sk<size_kind>.<extension>.
constexpr char kPictureOfSong[] =
    "SELECT c.artwork_id || '_sk' || c.size_kind || '.' || c.extension FROM item_to_artwork i "
    "JOIN cache_items c ON c.artwork_id = i.artwork_id "
    "WHERE i.item_id = ?1 AND c.status = 1 ORDER BY c.width DESC LIMIT 1";

struct Close {
    void operator()(sqlite3* database) const { sqlite3_close(database); }
    void operator()(sqlite3_stmt* statement) const { sqlite3_finalize(statement); }
};

}  // namespace

fs::path LibraryArtwork(const fs::path& library, uint64_t persistentId) {
    if (library.empty() || persistentId == 0) return {};
    sqlite3* opened = nullptr;
    const std::string file = PathToUtf8(library.parent_path() / "artwork.sqlite");
    const int result = sqlite3_open_v2(file.c_str(), &opened, SQLITE_OPEN_READONLY, nullptr);
    const std::unique_ptr<sqlite3, Close> database(opened);  // to close even when it could not be opened
    if (result != SQLITE_OK) return {};
    sqlite3_busy_timeout(database.get(), kBusyMs);

    sqlite3_stmt* prepared = nullptr;
    if (sqlite3_prepare_v2(database.get(), kPictureOfSong, -1, &prepared, nullptr) != SQLITE_OK) return {};
    const std::unique_ptr<sqlite3_stmt, Close> statement(prepared);
    sqlite3_bind_int64(statement.get(), 1, static_cast<sqlite3_int64>(persistentId));
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return {};
    const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0));
    // A name and nothing else: the picture is in that folder.
    const fs::path picture = name ? Utf8ToPath(name) : fs::path();
    if (picture.empty() || picture != picture.filename()) return {};
    std::error_code error;
    const fs::path found = library.parent_path() / "artwork" / picture;
    return fs::is_regular_file(found, error) ? found : fs::path();
}

}  // namespace ampify::win
