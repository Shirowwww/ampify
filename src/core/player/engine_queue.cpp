#include "engine_queue.hpp"

#include <array>
#include <cmath>
#include <utility>

#include "../airplay/plist.hpp"
#include "../library/album_tracks.hpp"
#include "engine_command.hpp"

namespace ampify {

namespace {

using airplay::Plist;
using engine::Path;
using engine::TextOf;

constexpr int64_t kPlaybackSubsystem = 2;
constexpr int64_t kPlayOrQueue = 5000;
constexpr int64_t kReadQueue = 5031;

// AMP.Services.PlayQueueSectionKind, by the names the engine gives.
constexpr std::array<std::pair<std::string_view, int32_t>, 5> kSectionKinds = {
    {{"history", 1}, {"current", 2}, {"manual", 3}, {"main", 4}, {"AutoPlay", 5}}};

std::string Command(int64_t command, int64_t commandId, std::optional<Plist> parameters = std::nullopt) {
    return engine::CommandText({kPlaybackSubsystem, command, std::nullopt, std::move(parameters)}, commandId);
}

bool IsDone(const Plist& answer) {
    return engine::ErrorIn(answer) == 0;
}

int32_t SectionKind(const std::string& name) {
    for (const auto& [known, kind] : kSectionKinds) {
        if (known == name) return kind;
    }
    return 0;
}

std::optional<AmpQueueEntry> ReadEntry(const Plist& item, int32_t sectionKind) {
    const Plist* id = item.Find("pqiID");
    if (!id || id->type != Plist::Type::Integer) return std::nullopt;
    AmpQueueEntry entry;
    entry.id = static_cast<uint64_t>(id->integer);
    entry.sectionKind = sectionKind;
    entry.title = TextOf(item.Find("line1"));
    entry.subtitle = TextOf(item.Find("line2"));
    const Plist* seconds = item.Find("duration");
    if (seconds && seconds->type == Plist::Type::Real) entry.durationRaw = std::llround(seconds->real * 1000);
    const std::string catalogId = TextOf(Path(&item, {"descriptor", "identifiers", "storeAdamID"}));
    if (IsCatalogId(catalogId)) entry.catalogId = catalogId;
    entry.libraryId = LibrarySongOf(TextOf(Path(&item, {"descriptor", "identifiers", "libraryItemID"})));
    return entry;
}

const char* ActionOf(QueuePosition position) { return position == QueuePosition::Next ? "queueNext" : "queueLater"; }

}  // namespace

std::string QueueLibrarySongCommand(const std::string& itemId, QueuePosition position, int64_t commandId) {
    Plist song = Plist::Dict({{"kind", Plist::String("song")},
                              {"identifiers", Plist::Dict({{"libraryItemID", Plist::String(itemId)}})}});
    Plist library = Plist::Dict({{"action", Plist::String(ActionOf(position))},
                                 {"shuffle", Plist::String("off")},
                                 {"items", Plist::Array({std::move(song)})}});
    return Command(kPlayOrQueue, commandId, Plist::Dict({{"libraryParams", std::move(library)}}));
}

std::string QueueSongCommand(const std::string& catalogId, QueuePosition position, int64_t commandId) {
    Plist song = Plist::Dict({{"id", Plist::String(catalogId)},
                              {"playParams", Plist::Dict({{"id", Plist::String(catalogId)},
                                                          {"kind", Plist::String("song")}})}});
    return Command(kPlayOrQueue, commandId,
                   Plist::Dict({{"action", Plist::String(ActionOf(position))},
                                {"storeParams", Plist::Dict({{"items", Plist::Array({std::move(song)})}})}}));
}

std::string ReadQueueCommand(int64_t commandId) { return Command(kReadQueue, commandId); }

bool IsCommandDone(std::string_view answer) {
    const std::optional<Plist> read = engine::ReadAnswer(answer);
    return read && IsDone(*read);
}

std::optional<std::vector<AmpQueueEntry>> QueueInAnswer(std::string_view answer) {
    const std::optional<Plist> read = engine::ReadAnswer(answer);
    const Plist* sections = read && IsDone(*read) ? Path(&*read, {"responseDict", "Sections"}) : nullptr;
    if (!sections || sections->type != Plist::Type::Array) return std::nullopt;
    std::vector<AmpQueueEntry> entries;
    for (const Plist& section : sections->items) {
        const Plist* items = section.Find("items");
        if (!items) continue;
        const int32_t kind = SectionKind(TextOf(section.Find("kind")));
        for (const Plist& item : items->items) {
            if (std::optional<AmpQueueEntry> entry = ReadEntry(item, kind)) entries.push_back(*std::move(entry));
        }
    }
    return entries;
}

}  // namespace ampify
