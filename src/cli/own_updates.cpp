#include "own_updates.hpp"

#include <algorithm>
#include <sstream>

#include "../core/base/shared_file.hpp"
#include "../core/base/text_util.hpp"
#include "../core/extensions/manifest.hpp"

namespace ampify {

namespace {

constexpr std::int64_t kKeptSeconds = 7 * 24 * 60 * 60;
constexpr size_t kMostUpdates = 100;

std::filesystem::path FileOf(const KitLayout& kit) { return kit.Cache() / "own-updates.txt"; }

}  // namespace

std::vector<OwnUpdate> ParseOwnUpdates(std::string_view text, std::int64_t now) {
    std::vector<OwnUpdate> updates;
    std::istringstream lines{std::string(text)};
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        OwnUpdate update;
        if (!(words >> update.at >> update.id >> update.version)) continue;
        if (!IsElementId(update.id) || !IsReleaseVersion(update.version)) continue;
        if (update.at > now || now - update.at > kKeptSeconds) continue;  // the clock may have been set back
        updates.push_back(std::move(update));
    }
    std::ranges::stable_sort(updates, std::ranges::greater{}, &OwnUpdate::at);
    if (updates.size() > kMostUpdates) updates.resize(kMostUpdates);
    return updates;
}

std::vector<OwnUpdate> ReadOwnUpdates(const KitLayout& kit, std::int64_t now) {
    return ParseOwnUpdates(ReadWholeFile(FileOf(kit)).value_or(""), now);
}

bool NoteOwnUpdate(const KitLayout& kit, const OwnUpdate& update, std::string& error) {
    const FileTurn turn(FileOf(kit));  // the launcher's daily update and the kernel's may run at once
    if (!turn.Taken()) {
        error = "another ampify is writing " + PathToUtf8(FileOf(kit));
        return false;
    }
    std::vector<OwnUpdate> updates = ReadOwnUpdates(kit, update.at);
    std::erase_if(updates, [&](const OwnUpdate& earlier) { return earlier.id == update.id; });
    updates.insert(updates.begin(), update);
    std::string text;
    for (const OwnUpdate& each : updates) text += std::to_string(each.at) + " " + each.id + " " + each.version + "\n";
    return WriteTextFile(FileOf(kit), text, error);
}

}  // namespace ampify
