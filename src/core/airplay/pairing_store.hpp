#pragma once

// The credentials of the paired Apple TVs, pyatv's text per device id, in one JSON file.

#include <filesystem>
#include <map>
#include <string>

namespace ampify::airplay {

class PairingStore {
public:
    explicit PairingStore(std::filesystem::path file) : m_file(std::move(file)) {}

    std::map<std::string, std::string> All() const;  // device id -> credentials text

    // Keeps a pairing at once, and writes the file when it can: one that is there but cannot be read (held by another
    // program) is left as it is, since writing it again would drop the other devices, and tried again at the next Save.
    void Add(const std::string& deviceId, const std::string& credentials);
    void Save();

private:
    std::filesystem::path m_file;
    std::map<std::string, std::string> m_unsaved;
};

}  // namespace ampify::airplay
