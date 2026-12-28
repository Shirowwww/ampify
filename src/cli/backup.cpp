#include "backup.hpp"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "internal.hpp"
#include "../core/base/shared_file.hpp"
#include "../core/base/text_util.hpp"
#include "../core/kit/kit_layout.hpp"

namespace ampify {

namespace {

// A name is only ever used as one folder name, so it must not carry a separator or a parent reference.
bool IsSafeBackupName(std::string_view name) {
    if (name.empty() || name == "." || name == "..") return false;
    return name.find_first_of("/\\:") == std::string_view::npos;
}

}  // namespace

// A whole-tree std::filesystem::copy onto an existing folder fails on some Windows C++ runtimes, hence the walk.
bool CopyTree(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error) {
    std::error_code ec;
    std::filesystem::file_status status = std::filesystem::symlink_status(from, ec);
    if (ec || status.type() == std::filesystem::file_type::not_found) return true;
    if (std::filesystem::is_symlink(status)) return true;

    if (std::filesystem::is_directory(status)) {
        std::filesystem::create_directories(to, ec);
        if (ec) {
            error = "cannot create folder: " + PathToUtf8(to);
            return false;
        }
        for (const auto& entry : std::filesystem::directory_iterator(from, ec)) {
            // An author's node_modules (esbuild, types) never goes into the kit: it can hold thousands of files.
            if (entry.path().filename() == "node_modules") continue;
            if (!CopyTree(entry.path(), to / entry.path().filename(), error)) return false;
        }
        return true;
    }

    std::filesystem::create_directories(to.parent_path(), ec);
    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        error = "cannot copy: " + PathToUtf8(from) + " (" + ec.message() + ")";
        return false;
    }
    return true;
}

namespace {

// Empties the kit's configuration: settings.txt and the four element folders. Nothing else is touched.
bool ClearConfiguration(const KitLayout& kit, std::string& error) {
    std::error_code ec;
    std::filesystem::remove(kit.Settings(), ec);
    for (std::string_view folder : kElementKindFolders) {
        std::filesystem::remove_all(kit.Root() / folder, ec);
        if (ec) {
            error = "cannot delete: " + PathToUtf8(kit.Root() / folder);
            return false;
        }
    }
    return true;
}

}  // namespace

std::optional<std::string> CreateBackup(const KitLayout& kit, std::string& error) {
    std::string name = cli::LocalTimeText("%Y%m%d-%H%M%S");
    std::filesystem::path target = kit.Backups() / name;
    for (int suffix = 2; std::filesystem::exists(target); suffix++) {
        name = cli::LocalTimeText("%Y%m%d-%H%M%S") + "-" + std::to_string(suffix);
        target = kit.Backups() / name;
    }

    // Apple Music may be replacing the settings: read as such, for a backup without them would restore without them.
    std::error_code made;
    std::filesystem::create_directories(target, made);
    const std::optional<std::string> settings = ReadWholeFile(kit.Settings());
    if (settings ? WriteFileAtomically(target / kSettingsFile, *settings) != WriteResult::Written
                 : !IsMissing(kit.Settings())) {
        error = "cannot copy: " + PathToUtf8(kit.Settings());
        return std::nullopt;
    }
    for (std::string_view folder : kElementKindFolders) {
        std::error_code ec;
        std::filesystem::create_directories(target / folder, ec);
        if (ec) {
            error = "cannot create folder: " + PathToUtf8(target / folder);
            return std::nullopt;
        }
        if (!CopyTree(kit.Root() / folder, target / folder, error)) return std::nullopt;
    }
    return name;
}

std::vector<std::string> ListBackups(const KitLayout& kit) {
    std::vector<std::string> names;
    std::error_code ec;
    if (!std::filesystem::is_directory(kit.Backups(), ec)) return names;
    for (const auto& entry : std::filesystem::directory_iterator(kit.Backups(), ec)) {
        if (entry.is_directory(ec)) names.push_back(PathToUtf8(entry.path().filename()));
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool RestoreBackup(const KitLayout& kit, std::string_view name, std::string& error) {
    if (!IsSafeBackupName(name)) {
        error = "invalid backup name: " + std::string(name);
        return false;
    }
    std::filesystem::path source = kit.Backups() / Utf8ToPath(name);
    std::error_code ec;
    if (!std::filesystem::is_directory(source, ec)) {
        error = "backup not found: " + std::string(name);
        return false;
    }

    // Keep the current state, so a restore that turns out to be wrong can itself be rolled back.
    if (!CreateBackup(kit, error)) return false;

    if (!ClearConfiguration(kit, error)) return false;
    if (std::filesystem::exists(source / kSettingsFile) &&
        !CopyTree(source / kSettingsFile, kit.Settings(), error)) {
        return false;
    }
    for (std::string_view folder : kElementKindFolders) {
        if (!CopyTree(source / folder, kit.Root() / folder, error)) return false;
    }
    return true;
}

}  // namespace ampify
