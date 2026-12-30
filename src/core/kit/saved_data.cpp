#include "saved_data.hpp"

#include <algorithm>
#include <array>
#include <system_error>

#include "../base/json.hpp"
#include "../base/shared_file.hpp"
#include "../base/text_util.hpp"
#include "../extensions/element_ref.hpp"

namespace ampify {

namespace {

constexpr std::string_view kSuffix = ".json";

std::optional<Json::Object> ReadObject(std::string_view text) {
    std::optional<Json> root = Json::Parse(WithoutBom(text));
    if (!root || !root->AsObject()) return std::nullopt;
    return *root->AsObject();
}

void CollectIds(const std::filesystem::path& folder, std::vector<std::string>& ids) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
        const std::string name = PathToUtf8(entry.path().filename());
        if (!name.ends_with(kSuffix)) continue;
        std::string id = name.substr(0, name.size() - kSuffix.size());
        if (IsElementId(id)) ids.push_back(std::move(id));  // not "<id>.damaged.json"
    }
}

}  // namespace

std::filesystem::path SavedDataFile(const std::filesystem::path& kit, std::string_view id) {
    return kit / kStorageFolder / Utf8ToPath(std::string(id) + std::string(kSuffix));
}

std::filesystem::path PutBackFile(const std::filesystem::path& kit, std::string_view id) {
    return kit / kStorageFolder / "restored" / Utf8ToPath(std::string(id) + std::string(kSuffix));
}

std::vector<std::string> SavedDataIds(const std::filesystem::path& kit) {
    std::vector<std::string> ids;
    CollectIds(kit / kStorageFolder, ids);
    CollectIds(PutBackFile(kit, "any").parent_path(), ids);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

std::optional<SavedData> ReadSavedData(const std::filesystem::path& kit, std::string_view id, std::string& error) {
    SavedData found;
    for (const std::filesystem::path& file : {PutBackFile(kit, id), SavedDataFile(kit, id)}) {
        std::optional<std::string> text = ReadWholeFile(file);
        if (!text && !IsMissing(file)) {
            error = "cannot read: " + PathToUtf8(file);
            return std::nullopt;
        }
        if (!text || text->empty()) continue;
        if (ReadObject(*text)) return SavedData{std::move(*text), false};
        found = {std::move(*text), true};
    }
    return found;
}

bool IsPrivateStorageKey(std::string_view key) {
    constexpr std::array<std::string_view, 3> kNames{"session", "token", "webToken"};
    return key.starts_with("private.") || std::find(kNames.begin(), kNames.end(), key) != kNames.end();
}

std::string WithoutPrivateData(std::string_view json) {
    std::optional<Json::Object> values = ReadObject(json);
    if (!values) return "{}";
    std::erase_if(*values, [](const auto& member) { return IsPrivateStorageKey(member.first); });
    return Json(std::move(*values)).Dump();
}

std::optional<std::string> SavedDataToPutBack(const std::filesystem::path& kit, std::string_view id,
                                              std::string_view json, std::string& error) {
    std::optional<Json::Object> values = ReadObject(json);
    if (!values) {
        error = "unreadable saved data: " + std::string(id);
        return std::nullopt;
    }
    Json merged(std::move(*values));
    const std::optional<SavedData> current = ReadSavedData(kit, id, error);
    if (!current) return std::nullopt;
    const std::optional<Json::Object> here = ReadObject(current->text);
    for (const auto& [key, value] : here.value_or(Json::Object{})) {
        if (IsPrivateStorageKey(key) && !merged.Find(key)) merged.Set(key, value);
    }
    return merged.Dump();
}

void TakePutBackData(const std::filesystem::path& kit, std::string_view id) {
    const std::filesystem::path waiting = PutBackFile(kit, id);
    if (!IsMissing(waiting)) MoveOver(waiting, SavedDataFile(kit, id));
}

}  // namespace ampify
