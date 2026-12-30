// Profiles of settings, and export and import of the kit: settings, elements and what the elements saved. The files of
// the app itself are never part of them.

#include <algorithm>
#include <optional>
#include <set>
#include <string_view>
#include <system_error>

#include "../core/base/settings_catalog.hpp"
#include "../core/base/shared_file.hpp"
#include "../core/base/text_util.hpp"
#include "archive.hpp"
#include "backup.hpp"
#include "element.hpp"
#include "internal.hpp"
#include "kit_swap.hpp"
#include "platform.hpp"
#include "zip_reader.hpp"
#include "zip_writer.hpp"
#include "../core/kit/kit_layout.hpp"
#include "../core/kit/saved_data.hpp"
#include "../core/theme/layout.hpp"

namespace ampify::cli {

namespace {

// The first entry of every export. Import refuses an archive without it, so a random zip is never unpacked.
constexpr std::string_view kExportMarker = "Ampify-EXPORT";
constexpr std::string_view kExportFormat = "format 1\n";

constexpr theme::LayoutKind kLayouts[] = {theme::LayoutKind::Sidebar, theme::LayoutKind::Home};

// The element whose saved data `entry` is, as "storage/<id>.json"; empty for another entry.
std::string SavedDataOwner(std::string_view entry) {
    const std::string folder = std::string(kStorageFolder) + "/";
    constexpr std::string_view kSuffix = ".json";
    if (!entry.starts_with(folder) || !entry.ends_with(kSuffix)) return {};
    std::string id(entry.substr(folder.size(), entry.size() - folder.size() - kSuffix.size()));
    return IsElementId(id) ? id : std::string();
}

// Names an import accepts: the marker, settings.txt, the layout files, what the elements saved, and the four element
// folders. Anything else is refused.
bool IsExportEntry(const std::string& entry) {
    if (entry == kExportMarker || entry == kSettingsFile || !SavedDataOwner(entry).empty()) return true;
    if (entry == std::string(kStorageFolder) + "/") return true;
    for (theme::LayoutKind kind : kLayouts) {
        if (entry == theme::LayoutFileName(kind)) return true;
    }
    for (std::string_view kind : kElementKindNames) {
        std::string prefix = std::string(FolderOfKind(kind)) + "/";
        if (entry.compare(0, prefix.size(), prefix) == 0) return true;
    }
    return false;
}

// The key of one line of settings.txt; empty for a blank line or a comment.
std::string KeyOfLine(std::string_view line) {
    std::string_view trimmed = TrimSpace(line);
    size_t equals = trimmed.find('=');
    if (trimmed.empty() || trimmed.front() == '#' || equals == std::string_view::npos) return {};
    return std::string(TrimSpace(trimmed.substr(0, equals)));
}

// Calls `visit` with each line of `text`, its line break included.
template <typename Visit>
void ForEachLine(std::string_view text, Visit visit) {
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find('\n', start);
        end = end == std::string_view::npos ? text.size() : end + 1;
        visit(text.substr(start, end - start));
        start = end;
    }
}

// settings.txt without its secret keys (remote.token): they stay on this computer, out of exports and profiles.
std::string WithoutSecrets(std::string_view text) {
    std::string kept;
    ForEachLine(text, [&kept](std::string_view line) {
        if (!IsSecretSetting(KeyOfLine(line))) kept += line;
    });
    return kept;
}

// `text` with this computer's secret keys added where it has none: a profile or an import leaves the remote's
// token, and the devices paired with it, as they were.
std::string WithSecretsOf(std::string text, const Settings& current) {
    std::set<std::string> present;
    ForEachLine(text, [&present](std::string_view line) { present.insert(KeyOfLine(line)); });
    std::string lineEnd = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    for (const KitSetting& row : FixedKitSettings()) {
        std::optional<std::string> value = current.Get(std::string(row.key));
        if (!row.secret || !value || present.count(std::string(row.key))) continue;
        if (!text.empty() && text.back() != '\n') text += lineEnd;
        text += std::string(row.key) + " = " + *value + lineEnd;
    }
    return text;
}

// Profile names use the same rules as element ids: they become folder names.
bool CheckProfileName(Context& ctx, const std::string& name) {
    if (IsElementId(name)) return true;
    ctx.err << "ampify: invalid profile name: " << name << " (lowercase letters, digits and hyphens, 2 to 40 characters)\n";
    return false;
}

int ProfileList(Context& ctx) {
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(ctx.kit.Profiles(), ec)) {
        if (!entry.is_directory(ec)) continue;
        if (!std::filesystem::is_regular_file(entry.path() / kSettingsFile, ec)) continue;
        names.push_back(Utf8(entry.path().filename()));
    }
    std::sort(names.begin(), names.end());
    if (names.empty()) {
        ctx.out << "No profile. Create one with ampify profile save <name>.\n";
        return 0;
    }
    for (const std::string& name : names) ctx.out << name << "\n";
    return 0;
}

// Puts `text` in place of the settings, keeping their secrets. A running Apple Music saves its own changes to that file:
// without this turn, it could write its older copy over the new one.
bool ReplaceSettings(Context& ctx, const std::string& text, std::string& error) {
    const FileTurn turn(ctx.kit.Settings());
    if (!turn.Taken()) {
        error = "in use by another program: " + PathToUtf8(ctx.kit.Settings());
        return false;
    }
    Settings current;
    if (!current.Load(ctx.kit.Settings())) {  // replaced all the same, they would take the remote's token with them
        error = "cannot read: " + PathToUtf8(ctx.kit.Settings());
        return false;
    }
    return WriteTextFile(ctx.kit.Settings(), WithSecretsOf(text, current), error);
}

int ProfileSave(Context& ctx, const std::string& name) {
    std::string text;
    // No settings yet: the profile starts empty. Settings that cannot be read must not replace a good profile.
    if (!ReadWholeFile(ctx.kit.Settings(), text) && !IsMissing(ctx.kit.Settings())) {
        return Failure(ctx, "cannot read: " + Utf8(ctx.kit.Settings()));
    }
    std::string error;
    const std::filesystem::path profile = ctx.kit.Profiles() / name / kSettingsFile;
    if (!WriteTextFile(profile, WithoutSecrets(TextAsUtf8(text)), error)) return Failure(ctx, error);
    ctx.out << "Profile " << name << " saved. It only holds the settings, not the elements.\n";
    return 0;
}

int ProfileUse(Context& ctx, const std::string& name) {
    std::string text;
    const std::filesystem::path profile = ctx.kit.Profiles() / name / kSettingsFile;
    if (!ReadWholeFile(profile, text)) return Failure(ctx, "profile not found: " + name);

    // The settings being replaced are saved first, so the switch can be undone with ampify restore --backup.
    std::string error;
    std::optional<std::string> snapshot = CreateBackup(ctx.kit, error);
    if (!snapshot) return Failure(ctx, error);
    if (!ReplaceSettings(ctx, text, error)) return Failure(ctx, error);
    ctx.out << "Profile " << name << " loaded. Previous state backed up: " << *snapshot << ". Run ampify apply.\n";
    return 0;
}

int ProfileDelete(Context& ctx, const std::string& name) {
    std::error_code ec;
    std::filesystem::path folder = ctx.kit.Profiles() / name;
    if (!std::filesystem::is_directory(folder, ec)) return Failure(ctx, "profile not found: " + name);
    std::filesystem::remove_all(folder, ec);
    if (ec) return Failure(ctx, "cannot delete: " + name);
    ctx.out << "Profile " << name << " deleted. The current settings are unchanged.\n";
    return 0;
}

}  // namespace

int CmdProfile(Context& ctx) {
    const std::vector<std::string>& args = ctx.options.positional;
    if (args.size() < 2) return Usage(ctx, "profile takes list, save, use or delete");
    const std::string& action = args[1];

    if (action == "list") {
        if (args.size() != 2) return Usage(ctx, "profile list takes no argument");
        return ProfileList(ctx);
    }
    if (action != "save" && action != "use" && action != "delete") {
        return Usage(ctx, "unknown action for profile: " + action);
    }
    if (args.size() != 3) return Usage(ctx, "profile " + action + " needs a profile name");
    if (!CheckProfileName(ctx, args[2])) return 1;

    if (action == "save") return ProfileSave(ctx, args[2]);
    if (action == "use") return ProfileUse(ctx, args[2]);
    return ProfileDelete(ctx, args[2]);
}

namespace {

// Every file of an export: the marker, the settings and the layouts, what the elements saved, then the elements. Those
// that ship with Ampify stay out: an older copy of them would take the place of the installed one.
bool FilesToExport(Context& ctx, std::vector<ZipSource>& files, std::string& error) {
    files.push_back({std::string(kExportMarker), {}, std::string(kExportFormat)});
    if (!IsMissing(ctx.kit.Settings())) {
        std::string text;
        if (!ReadWholeFile(ctx.kit.Settings(), text)) {
            error = "cannot read: " + Utf8(ctx.kit.Settings());
            return false;
        }
        files.push_back({std::string(kSettingsFile), {}, WithoutSecrets(TextAsUtf8(text))});
    }
    for (theme::LayoutKind kind : kLayouts) {
        const std::string name(theme::LayoutFileName(kind));
        if (!IsMissing(ctx.kit.Root() / name)) files.push_back({name, ctx.kit.Root() / name, {}});
    }
    for (const std::string& id : SavedDataIds(ctx.kit.Root())) {
        const std::optional<SavedData> saved = ReadSavedData(ctx.kit.Root(), id, error);
        if (!saved) return false;
        if (saved->damaged) ctx.out << "Left out: what " << id << " saved is damaged.\n";
        if (saved->text.empty() || saved->damaged) continue;
        files.push_back({std::string(kStorageFolder) + "/" + id + ".json", {}, WithoutPrivateData(saved->text)});
    }
    for (std::string_view kind : kElementKindNames) {
        const std::string folder(FolderOfKind(kind));
        for (ZipSource& file : FilesUnder(ctx.kit.Folder(kind), folder)) {
            const std::string inside = file.name.substr(folder.size() + 1);
            if (!IsBundledElement(folder, inside.substr(0, inside.find('/')))) files.push_back(std::move(file));
        }
    }
    return true;
}

// What an export holds, once unpacked in `folder` and checked.
struct ImportPlan {
    struct Element {
        std::string kind;
        std::string id;
        std::string version;
        std::filesystem::path source;
    };
    std::filesystem::path folder;
    std::vector<Element> elements;
    std::vector<std::string> kept;  // lines about the elements of this kit that stay as they are
    std::vector<std::string> leftOut;  // lines about what is broken in the export: the rest is put back without it
    std::vector<std::string> problems;
    std::vector<std::string> savedBy;  // the elements whose saved data it holds
    bool settings = false;
};

// Why this kit keeps its own copy of the element: it ships with Ampify, or it is newer. Empty to take the export's.
std::string ReasonToKeep(const std::vector<InstalledElement>& here, const ImportPlan::Element& element) {
    if (IsBundledElement(FolderOfKind(element.kind), element.id)) return "comes with Ampify";
    for (const InstalledElement& installed : here) {
        if (installed.kind != element.kind || installed.id != element.id || !installed.Valid()) continue;
        if (CompareDottedVersions(installed.manifest->version, element.version) > 0) {
            return "newer here: " + installed.manifest->version;
        }
    }
    return {};
}

void PlanElements(const std::vector<InstalledElement>& here, std::string_view kind, ImportPlan& plan) {
    std::error_code ec;
    const std::filesystem::path folder = plan.folder / FolderOfKind(kind);
    if (!std::filesystem::is_directory(folder, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string name = Utf8(entry.path().filename());
        if (name.empty() || name[0] == '.') continue;

        // As the kernel reads it: the rules for authors would leave out an element that worked.
        const FolderValidation check = ValidateElementFolder(entry.path(), ManifestMode::Load);
        if (!check.ok()) {
            plan.leftOut.push_back(name + " (" + check.errors.front() + ")");
            continue;
        }
        if (ToString(check.manifest->kind) != kind) {
            plan.leftOut.push_back(name + " (the type does not match the folder " + std::string(FolderOfKind(kind)) + ")");
            continue;
        }
        ImportPlan::Element element{std::string(kind), check.manifest->id, check.manifest->version, entry.path()};
        const std::string reason = ReasonToKeep(here, element);
        if (reason.empty()) {
            plan.elements.push_back(std::move(element));
        } else {
            plan.kept.push_back(element.kind + " " + element.id + " (" + reason + ")");
        }
    }
}

ImportPlan PlanImport(const Context& ctx, const std::filesystem::path& folder) {
    ImportPlan plan;
    plan.folder = folder;
    const std::vector<InstalledElement> here = ListInstalled(ctx.kit);
    for (std::string_view kind : kElementKindNames) PlanElements(here, kind, plan);
    std::error_code ec;
    plan.settings = std::filesystem::is_regular_file(folder / kSettingsFile, ec);
    Settings probe;
    if (plan.settings && !probe.Load(folder / kSettingsFile)) plan.problems.push_back("unreadable settings.txt");
    for (const std::string& id : SavedDataIds(folder)) {
        std::string error;
        const std::optional<SavedData> saved = ReadSavedData(folder, id, error);
        if (!saved) {
            plan.problems.push_back(error);
        } else if (saved->damaged) {
            plan.leftOut.push_back("what " + id + " saved (damaged)");
        } else if (!saved->text.empty()) {
            plan.savedBy.push_back(id);
        }
    }
    return plan;
}

void PrintPlan(Context& ctx, const ImportPlan& plan) {
    ctx.out << "Content of the export:\n";
    for (const ImportPlan::Element& item : plan.elements) {
        ctx.out << "  " << item.kind << " " << item.id << " " << item.version << "\n";
    }
    for (const std::string& line : plan.kept) ctx.out << "  kept as it is: " << line << "\n";
    for (const std::string& line : plan.leftOut) ctx.out << "  left out: " << line << "\n";
    for (const std::string& id : plan.savedBy) ctx.out << "  what " << id << " saved\n";
    if (plan.settings) ctx.out << "  settings (replace settings.txt)\n";
    if (plan.elements.empty() && plan.savedBy.empty() && !plan.settings) ctx.out << "  nothing\n";
}

// Writes the whole plan with `swap`, or nothing.
bool WritePlan(Context& ctx, const ImportPlan& plan, KitSwap& swap, std::string& error) {
    for (const ImportPlan::Element& item : plan.elements) {
        if (!swap.Put(item.source, ctx.kit.Element(item.kind, item.id), error)) return false;
    }
    for (theme::LayoutKind kind : kLayouts) {
        const std::string name(theme::LayoutFileName(kind));
        if (!IsMissing(plan.folder / name) && !swap.Put(plan.folder / name, ctx.kit.Root() / name, error)) return false;
    }
    for (const std::string& id : plan.savedBy) {
        const std::optional<SavedData> saved = ReadSavedData(plan.folder, id, error);
        if (!saved || !StageSavedData(ctx.kit, id, saved->text, swap, error)) return false;
    }
    std::string text;
    if (plan.settings && !ReadWholeFile(plan.folder / kSettingsFile, text)) {
        error = "settings not imported";
        return false;
    }
    return swap.Commit([&](std::string& why) { return !plan.settings || ReplaceSettings(ctx, text, why); }, error);
}

// Checks the archive's list, then unpacks it in `folder`. False with the reason: not an export, or not a safe one.
bool UnpackExport(const std::filesystem::path& archive, const std::filesystem::path& folder, std::string& error) {
    std::vector<std::string> entries;
    const std::optional<std::vector<StoredEntry>> stored = ReadStoredZip(archive);
    for (const StoredEntry& entry : stored.value_or(std::vector<StoredEntry>())) entries.push_back(entry.name);
    if (!stored && !platform::ListZip(archive, entries, error)) return false;
    error = CheckArchiveListing(entries);
    if (!error.empty()) return false;
    if (std::find(entries.begin(), entries.end(), std::string(kExportMarker)) == entries.end()) {
        error = "this file is not an ampify export";
        return false;
    }
    for (const std::string& entry : entries) {
        if (IsExportEntry(entry)) continue;
        error = "unexpected entry in an export: " + entry;
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    return stored ? UnpackStoredZip(archive, *stored, folder, error) : platform::ExtractZip(archive, folder, error);
}

// Shows what the unpacked export holds, asks, backs up what is there, then writes it. The kit is not touched before.
int ImportFrom(Context& ctx, const std::filesystem::path& folder) {
    const ImportPlan plan = PlanImport(ctx, folder);
    if (!plan.problems.empty()) {
        ctx.err << "Import refused, nothing was written:\n";
        for (const std::string& problem : plan.problems) ctx.err << "  - " << problem << "\n";
        return 1;
    }
    PrintPlan(ctx, plan);
    if (ctx.options.dryRun) {
        ctx.out << "Dry run: nothing was written.\n";
        return 0;
    }
    if (!ctx.options.yes) {
        ctx.out << "Replace these elements and settings? (yes/no) " << std::flush;
        std::string answer;
        std::getline(ctx.in, answer);
        if (!IsYes(answer)) {
            ctx.out << "Import cancelled.\n";
            return 0;
        }
    }
    std::string error;
    const std::optional<std::string> snapshot = CreateBackup(ctx.kit, error, BackupScope::Everything);
    if (!snapshot) return Failure(ctx, error);
    KitSwap swap;
    if (!WritePlan(ctx, plan, swap, error)) return Failure(ctx, error + swap.WhatIsLeft(*snapshot));
    ctx.out << "Import done. " << kBackedUpAs << *snapshot << ".\n";
    ReloadEverything(ctx);
    return 0;
}

}  // namespace

int CmdExport(Context& ctx) {
    const std::vector<std::string>& args = ctx.options.positional;
    if (args.size() != 2) return Usage(ctx, "export needs the .zip file to write");

    const std::filesystem::path archive = Utf8ToPath(args[1]);
    std::error_code ec;
    if (!ctx.options.yes && std::filesystem::exists(archive, ec)) {
        return Failure(ctx, "the file already exists: " + Utf8(archive) + " (--yes to replace it)");
    }
    std::vector<ZipSource> files;
    std::string error;
    if (!FilesToExport(ctx, files, error)) return Failure(ctx, error);
    // Written beside it first: a full disk must not leave half an export where a good one was.
    const std::filesystem::path part = TemporaryBeside(archive);
    if (!WriteZip(part, files, error)) {
        RemoveQuietly(part);
        return Failure(ctx, error);
    }
    if (!MoveOver(part, archive)) {
        RemoveQuietly(part);
        return Failure(ctx, "cannot write: " + Utf8(archive));
    }
    ctx.out << "Export written: " << Utf8(archive) << " (" << files.size() << " file(s)). "
            << "The app files are not included.\n";
    return 0;
}

int CmdImport(Context& ctx) {
    const std::vector<std::string>& args = ctx.options.positional;
    if (args.size() != 2) return Usage(ctx, "import needs the .zip file of an export");

    const std::filesystem::path archive = Utf8ToPath(args[1]);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(archive, ec)) return Failure(ctx, "file not found: " + args[1]);

    const std::filesystem::path staging = platform::TemporaryFile("ampify-import");
    std::string error;
    const int code = UnpackExport(archive, staging, error) ? ImportFrom(ctx, staging) : Failure(ctx, error);
    RemoveQuietly(staging);
    return code;
}

}  // namespace ampify::cli
