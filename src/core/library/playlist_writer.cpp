#include "playlist_writer.hpp"

#include <atomic>
#include <mutex>
#include <utility>

#include "../base/json.hpp"
#include "../base/text_util.hpp"
#include "album_tracks.hpp"

namespace ampify {

namespace {

constexpr int kDone = 200;
constexpr int64_t kFirstCommandId = 0x40000000;  // away from the numbers of the queue's commands

int64_t NextCommandId() {
    static std::atomic<int64_t> last{kFirstCommandId};
    return ++last;
}

std::mutex& OwnersMutex() {
    static std::mutex& mutex = *new std::mutex;  // never destroyed: worker threads may still use it at exit
    return mutex;
}

HttpResponse Done() { return {kDone, "{}"}; }

// The owners file, an object of persistent ids to element ids. Under OwnersMutex. Nothing when it exists but cannot be
// read: taken for an empty one, it would be written over.
std::optional<Json::Object> ReadOwners(const std::filesystem::path& file) {
    const std::optional<std::string> text = ReadWholeFile(file);
    if (!text) {
        std::error_code error;
        if (std::filesystem::exists(file, error) || error) return std::nullopt;
        return Json::Object{};
    }
    const std::optional<Json> json = Json::Parse(*text);
    if (!json || !json->AsObject()) return std::nullopt;
    return *json->AsObject();
}

bool IsOwner(const Json::Object& owners, uint64_t playlist, const std::string& elementId) {
    const std::string id = PersistentIdText(playlist);
    for (const auto& [key, value] : owners) {
        if (key == id) return value.AsString() && *value.AsString() == elementId;
    }
    return false;
}

}  // namespace

std::string PlaylistEntryText(const PlaylistEntry& entry) {
    return PersistentIdText(entry.entryId) + "-" + PersistentIdText(entry.trackId);
}

std::optional<PlaylistEntry> ParsePlaylistEntry(std::string_view text) {
    constexpr std::size_t kDigits = 16;
    if (text.size() != 2 * kDigits + 1 || text[kDigits] != '-') return std::nullopt;
    const PlaylistEntry entry{ParsePersistentId(text.substr(0, kDigits)), ParsePersistentId(text.substr(kDigits + 1))};
    if (entry.entryId == 0 || entry.trackId == 0) return std::nullopt;
    return entry;
}

PlaylistWriter::PlaylistWriter(PlaylistHost& host, std::filesystem::path library, std::string elementId,
                               std::function<bool()> stopped)
    : m_host(host), m_database(LibraryDatabaseId(library)), m_elementId(std::move(elementId)), m_stopped(std::move(stopped)) {}

std::optional<airplay::Plist> PlaylistWriter::Do(const engine::Command& command, std::string& failure) {
    if (m_database == 0) {
        failure = "no Apple Music library was found";
        return std::nullopt;
    }
    if (m_stopped && m_stopped()) {
        failure = "the extension stopped";
        return std::nullopt;
    }
    const std::string text = m_host.AskEngine(engine::CommandText(command, NextCommandId()), failure);
    if (text.empty()) {
        if (failure.empty()) failure = "Apple's engine did not answer";
        return std::nullopt;
    }
    std::optional<airplay::Plist> answer = engine::ReadAnswer(text);
    const std::optional<int64_t> error = answer ? engine::ErrorIn(*answer) : std::nullopt;
    if (error == 0) return answer;
    failure = error ? "Apple refused the change (error " + std::to_string(*error) + ")"
                    : "Apple's engine gave an answer Ampify cannot read";
    return std::nullopt;
}

bool PlaylistWriter::Made(uint64_t playlist) const {
    std::lock_guard<std::mutex> lock(OwnersMutex());
    const std::optional<Json::Object> owners = ReadOwners(m_host.PlaylistOwnersFile());
    return owners && IsOwner(*owners, playlist, m_elementId);
}

std::string PlaylistWriter::Refusal(uint64_t playlist) const {
    return Made(playlist) ? std::string() : "only a playlist this extension made can be changed";
}

HttpResponse PlaylistWriter::Create(const PlaylistDetails& details) {
    const std::filesystem::path file = m_host.PlaylistOwnersFile();
    std::lock_guard<std::mutex> lock(OwnersMutex());
    std::optional<Json::Object> owners = ReadOwners(file);
    // Checked first: a playlist whose maker is not written down could never be changed again.
    if (!owners) return {0, "playlists.json, in the Ampify folder, could not be read"};
    std::string failure;
    const std::optional<airplay::Plist> answer = Do(CreatePlaylistCommand(m_database, details), failure);
    if (!answer) return {0, failure};
    const std::optional<LibraryItemId> made =
        ParseLibraryItemId(engine::TextOf(engine::Path(&*answer, {"responseDict", "dbid"})));
    if (!made) return {0, "Apple made the playlist without saying which one it is"};
    const std::string id = PersistentIdText(made->persistent);
    owners->emplace_back(id, Json(m_elementId));
    std::string error;
    if (!WriteTextFile(file, Json(*std::move(owners)).Dump(), error)) {
        return {0, "the playlist was made, but Ampify could not write down who made it: " + error};
    }
    return {kDone, Json(Json::Object{{"id", Json(id)}}).Dump()};
}

HttpResponse PlaylistWriter::Edit(uint64_t playlist, const PlaylistDetails& details) {
    std::string failure = Refusal(playlist);
    if (!failure.empty() || !Do(EditPlaylistCommand(m_database, playlist, details), failure)) return {0, failure};
    return Done();
}

HttpResponse PlaylistWriter::Add(uint64_t playlist, const std::vector<std::string>& catalogIds,
                                 const std::optional<PlaylistEntry>& before) {
    std::string failure = Refusal(playlist);
    if (!failure.empty()) return {0, failure};
    std::size_t added = 0;
    for (const std::vector<std::string>& run : RunsWithoutRepeats(catalogIds, kSongsPerCommand)) {
        if (!Do(AddSongsCommand(m_database, playlist, run, before), failure)) {
            return {0, failure + " after " + std::to_string(added) + " of " + std::to_string(catalogIds.size()) + " songs"};
        }
        added += run.size();
    }
    return Done();
}

HttpResponse PlaylistWriter::Move(uint64_t playlist, const std::vector<PlaylistEntry>& entries,
                                  const PlaylistEntry& before) {
    std::string failure = Refusal(playlist);
    if (!failure.empty() || !Do(MoveEntriesCommand(m_database, playlist, entries, before), failure)) return {0, failure};
    return Done();
}

HttpResponse PlaylistWriter::Remove(uint64_t playlist, const std::vector<PlaylistEntry>& entries) {
    std::string failure = Refusal(playlist);
    if (!failure.empty()) return {0, failure};
    const std::optional<airplay::Plist> prepared = Do(PrepareRemovalCommand(m_database, playlist, entries), failure);
    if (!prepared) return {0, failure};
    const airplay::Plist* token = engine::Path(&*prepared, {"responseDict", "preflightToken"});
    if (!token) return {0, "Apple did not allow the songs to be removed"};
    if (!Do(RemoveEntriesCommand(m_database, playlist, entries, *token), failure)) return {0, failure};
    return Done();
}

}  // namespace ampify
