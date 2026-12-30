#include "program_files.hpp"

#include <system_error>

#include "../base/shared_file.hpp"
#include "../base/text_util.hpp"
#include "kit_layout.hpp"

namespace ampify {

namespace fs = std::filesystem;

namespace {

constexpr int kOldNames = 10;

fs::path With(const fs::path& file, const std::string& ending) {
    fs::path named = file;
    named += ending;
    return named;
}

// The first of file.old, file.1.old ... file.9.old that is free once the stale ones were removed.
fs::path OldFileName(const fs::path& file) {
    std::error_code ec;
    for (int i = 0; i < kOldNames; i++) {
        fs::path old = With(file, i == 0 ? ".old" : "." + std::to_string(i) + ".old");
        fs::remove(old, ec);
        if (!fs::exists(old, ec)) return old;
    }
    return With(file, ".last.old");
}

struct Replaced {
    fs::path destination;
    fs::path old;  // empty when there was no file before
};

void PutBack(const std::vector<Replaced>& done) {
    std::error_code ec;
    for (auto it = done.rbegin(); it != done.rend(); ++it) {
        fs::remove(it->destination, ec);
        if (!it->old.empty()) fs::rename(it->old, it->destination, ec);
    }
}

void RemoveCopies(const std::vector<ProgramFile>& files) {
    std::error_code ec;
    for (const ProgramFile& file : files) fs::remove(With(file.destination, ".new"), ec);
}

}  // namespace

std::vector<ProgramFile> FilesToInstall(const fs::path& source, const fs::path& target) {
    std::vector<ProgramFile> files;
    auto add = [&](std::string_view name) {
        std::error_code ec;
        const ProgramFile file{source / name, target / name};
        if (!fs::equivalent(file.source, file.destination, ec)) files.push_back(file);
    };
    for (std::string_view name : InstalledFiles()) add(name);
    for (std::string_view name : PackageTextFiles()) {
        std::error_code ec;
        if (fs::exists(source / name, ec)) add(name);
    }
    return files;
}

std::string ReplaceProgramFiles(const std::vector<ProgramFile>& files) {
    std::error_code ec;
    for (const ProgramFile& file : files) {
        fs::copy_file(file.source, With(file.destination, ".new"), fs::copy_options::overwrite_existing, ec);
        if (ec) {
            const std::string reason = ec.message();
            RemoveCopies(files);
            return "cannot copy to " + PathToUtf8(file.destination) + " (" + reason + ")";
        }
        // Windows writes a rename down before the bytes of a new file: a power cut would leave an empty launcher, and
        // Apple Music, which Windows starts through it, would not open any more.
        FlushToDisk(With(file.destination, ".new"));
    }
    std::vector<Replaced> done;
    for (const ProgramFile& file : files) {
        Replaced step{file.destination, {}};
        if (fs::exists(file.destination, ec)) {
            step.old = OldFileName(file.destination);
            fs::rename(file.destination, step.old, ec);
        }
        if (!ec) {
            done.push_back(step);
            fs::rename(With(file.destination, ".new"), file.destination, ec);
        }
        if (ec) {
            PutBack(done);
            RemoveCopies(files);
            return "cannot replace " + PathToUtf8(file.destination);
        }
    }
    return {};
}

bool ReplaceFolder(const std::filesystem::path& staged, const std::filesystem::path& destination, std::string& error) {
    std::error_code ec;
    const std::filesystem::path previous =
        destination.parent_path() / Utf8ToPath("." + PathToUtf8(destination.filename()) + ".previous");
    std::filesystem::create_directories(destination.parent_path(), ec);
    if (std::filesystem::exists(destination, ec)) {
        // Only now: without `destination`, a swap was cut short and `previous` is the last copy.
        std::filesystem::remove_all(previous, ec);
        std::filesystem::rename(destination, previous, ec);
        if (ec) {
            error = "cannot replace: " + PathToUtf8(destination);
            return false;
        }
    }
    std::filesystem::rename(staged, destination, ec);
    if (ec) {
        error = "cannot install: " + PathToUtf8(destination);
        if (std::filesystem::exists(previous, ec)) {
            std::filesystem::rename(previous, destination, ec);
            if (ec) error += " (the version before is in " + PathToUtf8(previous) + ")";
        }
        return false;
    }
    std::filesystem::remove_all(previous, ec);
    return true;
}

}  // namespace ampify
