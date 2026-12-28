#include "pairing_store.hpp"

#include <optional>

#include "../base/json.hpp"
#include "../base/text_util.hpp"

namespace ampify::airplay {

std::map<std::string, std::string> PairingStore::All() const {
    std::map<std::string, std::string> out = m_unsaved;
    const std::optional<std::string> text = ReadWholeFile(m_file);
    const std::optional<Json> root = text ? Json::Parse(*text) : std::nullopt;
    const Json::Object* object = root ? root->AsObject() : nullptr;
    for (const auto& [id, value] : object ? *object : Json::Object{}) {
        if (const std::string* credentials = value.AsString()) out.emplace(id, *credentials);
    }
    return out;
}

void PairingStore::Add(const std::string& deviceId, const std::string& credentials) {
    m_unsaved[deviceId] = credentials;
    Save();
}

void PairingStore::Save() {
    if (m_unsaved.empty()) return;
    std::error_code ec;
    if (std::filesystem::exists(m_file, ec) && !ReadWholeFile(m_file)) return;
    Json root(Json::Object{});
    for (const auto& [id, credentials] : All()) root.Set(id, Json(credentials));
    if (WriteFileAtomically(m_file, root.Dump(), Flush::OnDisk) == WriteResult::Written) m_unsaved.clear();
}

}  // namespace ampify::airplay
