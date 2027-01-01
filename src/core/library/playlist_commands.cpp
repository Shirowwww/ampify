#include "playlist_commands.hpp"

#include <algorithm>
#include <utility>

#include "album_tracks.hpp"

namespace ampify {

using airplay::Plist;
using engine::Command;

namespace {

constexpr int64_t kLibrarySubsystem = 1;
constexpr int64_t kCatalogSubsystem = 3;
constexpr int64_t kEdit = 1000;
constexpr int64_t kCreate = 1006;
constexpr int64_t kAddSongs = 1011;
constexpr int64_t kMove = 1018;
constexpr int64_t kPrepareRemoval = 1022;
constexpr int64_t kRemove = 1023;

// Apple's numbers for the properties of a playlist.
constexpr int64_t kPlaylistClass = 5;
constexpr char kListKind[] = "500";
constexpr int64_t kOrdinaryList = 18;
constexpr char kName[] = "4003";
constexpr char kDescription[] = "4005";
constexpr char kCover[] = "4025";
constexpr char kCoverRecipe[] = "4026";
// Says how Apple draws a cover of its own. It is needed next to a picture too, and this is the one that shows the picture.
constexpr char kPictureRecipe[] = R"({ "version":"0.0" })";
constexpr int64_t kCoverState = 4022;
constexpr int64_t kChanged = 111;
constexpr int64_t kNameProperty = 4003;
constexpr int64_t kCoverProperty = 4025;
constexpr int64_t kCoverRecipeProperty = 4026;

// The engine reads the library's id as a signed number.
int64_t Signed(uint64_t id) { return static_cast<int64_t>(id); }

Plist Properties(const PlaylistDetails& details, bool isNew) {
    std::vector<std::pair<std::string, Plist>> properties;
    if (isNew) properties.emplace_back(kListKind, Plist::Int(kOrdinaryList));
    if (details.name) properties.emplace_back(kName, Plist::String(*details.name));
    if (details.description) properties.emplace_back(kDescription, Plist::String(*details.description));
    if (!details.cover.empty()) {
        properties.emplace_back(kCover, Plist::Data(details.cover));
        properties.emplace_back(kCoverRecipe, Plist::String(kPictureRecipe));
    }
    return Plist::Data(airplay::EncodePlist(Plist::Dict({{"class", Plist::Int(kPlaylistClass)},
                                                         {"extra-prop-IDs", Plist::Array({Plist::Int(kCoverState)})},
                                                         {"properties", Plist::Dict(std::move(properties))}})));
}

Plist EntryIds(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries) {
    std::vector<Plist> ids;
    for (const PlaylistEntry& entry : entries) {
        ids.push_back(Plist::String(EntryLibraryItemId(database, playlist, entry.trackId, entry.entryId)));
    }
    return Plist::Array(std::move(ids));
}

Plist EntryId(uint64_t database, uint64_t playlist, const PlaylistEntry& entry) {
    return Plist::String(EntryLibraryItemId(database, playlist, entry.trackId, entry.entryId));
}

Plist PlaylistId(uint64_t database, uint64_t playlist) {
    return Plist::String(PlaylistLibraryItemId(database, playlist));
}

}  // namespace

Command CreatePlaylistCommand(uint64_t database, const PlaylistDetails& details) {
    return {kLibrarySubsystem, kCreate, Signed(database), Plist::Dict({{"dbprops", Properties(details, true)}})};
}

Command EditPlaylistCommand(uint64_t database, uint64_t playlist, const PlaylistDetails& details) {
    std::vector<Plist> changed = {Plist::Int(kChanged)};
    if (details.name) changed.push_back(Plist::Int(kNameProperty));
    changed.push_back(Plist::Int(kCoverState));
    if (!details.cover.empty()) {
        changed.push_back(Plist::Int(kCoverProperty));
        changed.push_back(Plist::Int(kCoverRecipeProperty));
    }
    return {kLibrarySubsystem, kEdit, Signed(database),
            Plist::Dict({{"[dbid]", Plist::Array({PlaylistId(database, playlist)})},
                         {"[dbprops]", Plist::Array({Properties(details, false)})},
                         {"[dbpropID]", Plist::Array(std::move(changed))}})};
}

Command AddSongsCommand(uint64_t database, uint64_t playlist, const std::vector<std::string>& catalogIds,
                        const std::optional<PlaylistEntry>& before) {
    std::vector<Plist> songs;
    for (const std::string& id : catalogIds) {
        songs.push_back(Plist::Dict({{"kind", Plist::String("song")},
                                     {"identifiers", Plist::Dict({{"storeAdamID", Plist::String(id)}})}}));
    }
    std::vector<std::pair<std::string, Plist>> parameters = {{"dbid", PlaylistId(database, playlist)},
                                                             {"[descriptor]", Plist::Array(std::move(songs))}};
    if (before) parameters.emplace_back("beforeItem", EntryId(database, playlist, *before));
    return {kCatalogSubsystem, kAddSongs, std::nullopt, Plist::Dict(std::move(parameters))};
}

Command MoveEntriesCommand(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries,
                           const PlaylistEntry& before) {
    return {kLibrarySubsystem, kMove, Signed(database),
            Plist::Dict({{"dbid", PlaylistId(database, playlist)},
                         {"[dbid]", EntryIds(database, playlist, entries)},
                         {"beforeItem", EntryId(database, playlist, before)}})};
}

Command PrepareRemovalCommand(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries) {
    return {kLibrarySubsystem, kPrepareRemoval, Signed(database),
            Plist::Dict({{"dbid", PlaylistId(database, playlist)},
                         {"[dbid]", EntryIds(database, playlist, entries)},
                         {"deleteEverywhere", Plist::Bool(false)}})};
}

Command RemoveEntriesCommand(uint64_t database, uint64_t playlist, const std::vector<PlaylistEntry>& entries,
                             const Plist& token) {
    return {kLibrarySubsystem, kRemove, Signed(database),
            Plist::Dict({{"dbid", PlaylistId(database, playlist)},
                         {"[dbid]", EntryIds(database, playlist, entries)},
                         {"deleteEverywhere", Plist::Bool(false)},
                         {"preflightToken", token},
                         {"deleteFiles", Plist::Bool(false)},
                         {"moveToTrash", Plist::Bool(false)}})};
}

std::vector<std::vector<std::string>> RunsWithoutRepeats(const std::vector<std::string>& catalogIds, std::size_t most) {
    std::vector<std::vector<std::string>> runs;
    for (const std::string& id : catalogIds) {
        const bool fits = !runs.empty() && runs.back().size() < most && std::ranges::find(runs.back(), id) == runs.back().end();
        if (!fits) runs.emplace_back();
        runs.back().push_back(id);
    }
    return runs;
}

}  // namespace ampify
