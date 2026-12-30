#include "backup.hpp"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "internal.hpp"
#include "kit_swap.hpp"
#include "../core/base/shared_file.hpp"
#include "../core/base/text_util.hpp"
#include "../core/kit/kit_layout.hpp"
#include "../core/kit/saved_data.hpp"
#include "../core/theme/layout.hpp"

namespace ampify {

namespace {

// A name is only ever used as one folder name, so it must not carry a separator or a parent reference.
bool IsSafeBackupName(std::string_view name) {
    if (name.empty()) return false;
    return name.front() != '.' && name.find_first_of("/\\:") == std::string_view::npos;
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
        if (ec) error = "cannot read: " + PathToUtf8(from) + " (" + ec.message() + ")";
        return !ec;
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

// sidebar.json and home.json, when there are any.
bool CopyLayouts(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error) {
    for (theme::LayoutKind kind : {theme::LayoutKind::Sidebar, theme::LayoutKind::Home}) {
        const std::string name(theme::LayoutFileName(kind));
        if (!CopyTree(from / name, to / name, error)) return false;
    }
    return true;
}

// The storage folder is made even when nothing was saved: it marks a snapshot of everything (HoldsEverything).
bool CopySavedData(const KitLayout& kit, const std::filesystem::path& target, std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(target / kStorageFolder, ec);
    if (ec) {
        error = "cannot create folder: " + PathToUtf8(target / kStorageFolder);
        return false;
    }
    for (const std::string& id : SavedDataIds(kit.Root())) {
        const std::optional<SavedData> saved = ReadSavedData(kit.Root(), id, error);
        if (!saved) return false;
        if (!saved->text.empty() && !WriteTextFile(SavedDataFile(target, id), saved->text, error)) return false;
    }
    return true;
}

// Everything a snapshot of `scope` holds, copied in `target`.
bool FillBackup(const KitLayout& kit, const std::filesystem::path& target, BackupScope scope, std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(target, ec);
    // Apple Music may be replacing the settings: read as such, for a backup without them would restore without them.
    const std::optional<std::string> settings = ReadWholeFile(kit.Settings());
    if (settings ? WriteFileAtomically(target / kSettingsFile, *settings) != WriteResult::Written
                 : !IsMissing(kit.Settings())) {
        error = "cannot copy: " + PathToUtf8(kit.Settings());
        return false;
    }
    for (std::string_view folder : kElementKindFolders) {
        std::filesystem::create_directories(target / folder, ec);
        if (ec) {
            error = "cannot create folder: " + PathToUtf8(target / folder);
            return false;
        }
        if (!CopyTree(kit.Root() / folder, target / folder, error)) return false;
    }
    return CopyLayouts(kit.Root(), target, error) && (scope != BackupScope::Everything || CopySavedData(kit, target, error));
}

bool IsWorkInProgress(const std::filesystem::path& entry) { return PathToUtf8(entry.filename()).starts_with('.'); }

// An element that ships with Ampify and is in place: the copy of an older release would stay until the next update.
bool StaysAsInstalled(const std::filesystem::path& here, std::string_view folder, const std::filesystem::path& name) {
    std::error_code ec;
    return IsBundledElement(folder, PathToUtf8(name)) && std::filesystem::exists(here / name, ec);
}

// The four element folders as `source` has them.
bool StageElements(const KitLayout& kit, const std::filesystem::path& source, KitSwap& swap, std::string& error) {
    for (std::string_view folder : kElementKindFolders) {
        std::error_code ec;
        const std::filesystem::path here = kit.Root() / folder;
        for (const auto& entry : std::filesystem::directory_iterator(source / folder, ec)) {
            const std::filesystem::path name = entry.path().filename();
            if (IsWorkInProgress(name) || StaysAsInstalled(here, folder, name)) continue;
            if (!swap.Put(entry.path(), here / name, error)) return false;
        }
        for (const auto& entry : std::filesystem::directory_iterator(here, ec)) {
            const std::filesystem::path name = entry.path().filename();
            if (IsWorkInProgress(name) || StaysAsInstalled(here, folder, name)) continue;
            if (!std::filesystem::exists(source / folder / name, ec)) swap.Remove(entry.path());
        }
    }
    return true;
}

bool HoldsEverything(const std::filesystem::path& snapshot) {
    std::error_code ec;
    return std::filesystem::is_directory(snapshot / kStorageFolder, ec);
}

// A layout the snapshot lacks goes when it holds everything. An older one says nothing of it: it stays.
bool StageLayouts(const KitLayout& kit, const std::filesystem::path& source, KitSwap& swap, std::string& error) {
    for (theme::LayoutKind kind : {theme::LayoutKind::Sidebar, theme::LayoutKind::Home}) {
        const std::string name(theme::LayoutFileName(kind));
        if (IsMissing(source / name)) {
            if (HoldsEverything(source)) swap.Remove(kit.Root() / name);
        } else if (!swap.Put(source / name, kit.Root() / name, error)) {
            return false;
        }
    }
    return true;
}

// An element that had saved nothing then starts again from nothing.
bool StageAllSavedData(const KitLayout& kit, const std::filesystem::path& source, KitSwap& swap, std::string& error) {
    if (!HoldsEverything(source)) return true;
    const std::vector<std::string> ids = SavedDataIds(source);
    for (const std::string& id : SavedDataIds(kit.Root())) {
        const bool known = std::binary_search(ids.begin(), ids.end(), id);
        if (!known && !StageSavedData(kit, id, "{}", swap, error)) return false;
    }
    for (const std::string& id : ids) {
        const std::optional<SavedData> saved = ReadSavedData(source, id, error);
        if (!saved) return false;
        if (!saved->text.empty() && !saved->damaged && !StageSavedData(kit, id, saved->text, swap, error)) return false;
    }
    return true;
}

// The settings of `source`, or none when it has none. A running Apple Music saves its own changes to that file: without
// this turn, it could write its older copy over the new one.
bool RestoreSettings(const KitLayout& kit, const std::filesystem::path& source, std::string& error) {
    const FileTurn turn(kit.Settings());
    if (!turn.Taken()) {
        error = "in use by another program: " + PathToUtf8(kit.Settings());
        return false;
    }
    if (!IsMissing(source / kSettingsFile)) {
        const std::optional<std::string> text = ReadWholeFile(source / kSettingsFile);
        if (text) return WriteTextFile(kit.Settings(), *text, error);
        error = "cannot read: " + PathToUtf8(source / kSettingsFile);
        return false;
    }
    std::error_code ec;
    std::filesystem::remove(kit.Settings(), ec);
    if (ec) error = "cannot delete: " + PathToUtf8(kit.Settings());
    return !ec;
}

}  // namespace

bool StageSavedData(const KitLayout& kit, std::string_view id, std::string_view json, KitSwap& swap, std::string& error) {
    const std::optional<std::string> text = SavedDataToPutBack(kit.Root(), id, json, error);
    return text && swap.PutText(*text, PutBackFile(kit.Root(), id), error);
}

std::optional<std::string> CreateBackup(const KitLayout& kit, std::string& error, BackupScope scope) {
    std::string name = cli::LocalTimeText("%Y%m%d-%H%M%S");
    std::filesystem::path target = kit.Backups() / name;
    for (int suffix = 2; std::filesystem::exists(target); suffix++) {
        name = cli::LocalTimeText("%Y%m%d-%H%M%S") + "-" + std::to_string(suffix);
        target = kit.Backups() / name;
    }

    // Listed only once whole: one stopped half way would restore half a kit.
    const std::filesystem::path part = kit.Backups() / Utf8ToPath("." + name + ".part");
    if (FillBackup(kit, part, scope, error)) {
        if (RenameSoon(part, target)) return name;
        error = "cannot write: " + PathToUtf8(target);
    }
    cli::RemoveQuietly(part);
    return std::nullopt;
}

std::vector<std::string> ListBackups(const KitLayout& kit) {
    std::vector<std::string> names;
    std::error_code ec;
    if (!std::filesystem::is_directory(kit.Backups(), ec)) return names;
    for (const auto& entry : std::filesystem::directory_iterator(kit.Backups(), ec)) {
        if (entry.is_directory(ec) && !IsWorkInProgress(entry.path())) names.push_back(PathToUtf8(entry.path().filename()));
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::optional<std::string> RestoreBackup(const KitLayout& kit, std::string_view name, std::string& error) {
    if (!IsSafeBackupName(name)) {
        error = "invalid backup name: " + std::string(name);
        return std::nullopt;
    }
    std::filesystem::path source = kit.Backups() / Utf8ToPath(name);
    std::error_code ec;
    if (!std::filesystem::is_directory(source, ec)) {
        error = "backup not found: " + std::string(name);
        return std::nullopt;
    }

    // Keep the current state, so a restore that turns out to be wrong can itself be rolled back.
    const std::optional<std::string> before =
        CreateBackup(kit, error, HoldsEverything(source) ? BackupScope::Everything : BackupScope::Configuration);
    if (!before) return std::nullopt;

    KitSwap swap;
    if (StageElements(kit, source, swap, error) && StageLayouts(kit, source, swap, error) &&
        StageAllSavedData(kit, source, swap, error) &&
        swap.Commit([&](std::string& why) { return RestoreSettings(kit, source, why); }, error)) {
        return before;
    }
    error += swap.WhatIsLeft(*before);
    return std::nullopt;
}

}  // namespace ampify
