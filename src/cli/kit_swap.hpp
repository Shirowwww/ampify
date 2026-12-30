#pragma once

// Puts several files and folders of the kit in place together, or none: an import or a restore stopped by a file in use
// used to leave half of each. Everything is copied beside its place first, then moved there by renames, which are undone
// when one of them fails.

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

class KitSwap {
public:
    KitSwap() = default;
    ~KitSwap();
    KitSwap(const KitSwap&) = delete;
    KitSwap& operator=(const KitSwap&) = delete;

    // A copy of `source`, a file or a folder, will take the place of `destination`.
    bool Put(const std::filesystem::path& source, const std::filesystem::path& destination, std::string& error);
    bool PutText(const std::string& text, const std::filesystem::path& destination, std::string& error);
    void Remove(const std::filesystem::path& destination);

    // Makes the changes, then `last` (what cannot be staged). When one fails, puts back what was there and returns false.
    bool Commit(const std::function<bool(std::string& error)>& last, std::string& error);

    // For a message, after a failure: nothing was changed, or `backup` holds what was there when some could not go back.
    std::string WhatIsLeft(std::string_view backup) const;

private:
    struct Step {
        std::filesystem::path destination;
        std::filesystem::path staged;  // empty to remove only
        std::filesystem::path previous;
        bool moved = false;   // what was there is in `previous`
        bool placed = false;  // what was staged is in place
    };
    std::vector<Step> m_steps;
    bool m_halfway = false;  // something could not be put back

    void AddStep(const std::filesystem::path& destination, const std::filesystem::path& staged);
    static bool Make(Step& step, std::string& error);
    void PutBack(std::string& error);
};

// std::filesystem::rename, tried again for a moment: an antivirus holds a folder just written.
bool RenameSoon(const std::filesystem::path& from, const std::filesystem::path& to);

}  // namespace ampify
