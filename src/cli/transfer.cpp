// Profiles of settings, and export and import of the kit. The files of the app itself are never part of them.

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
#include "platform.hpp"
#include "zip_writer.hpp"
#include "../core/kit/kit_layout.hpp"

namespace ampify::cli {

namespace {

// The first entry of every export. Import refuses an archive without it, so a random zip is never unpacked.
constexpr std::string_view kExportMarker = "Ampify-EXPORT";
constexpr std::string_view kExportFormat = "format 1\n";

// Names an import accepts: the marker, settings.txt, and the four element folders. Anything else is refused.
bool IsExportEntry(const std::string& entry) {
    if (entry == kExportMarker || entry == kSettingsFile) return true;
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

int CmdExport(Context& ctx) {
    const std::vector<std::string>& args = ctx.options.positional;
    if (args.size() != 2) return Usage(ctx, "export needs the .zip file to write");

    std::filesystem::path archive = Utf8ToPath(args[1]);
    std::error_code ec;
    if (std::filesystem::exists(archive, ec)) return Failure(ctx, "the file already exists: " + Utf8(archive));

    std::vector<ZipSource> files;
    files.push_back({std::string(kExportMarker), {}, std::string(kExportFormat)});
    if (!IsMissing(ctx.kit.Settings())) {
        std::string text;
        if (!ReadWholeFile(ctx.kit.Settings(), text)) return Failure(ctx, "cannot read: " + Utf8(ctx.kit.Settings()));
        files.push_back({std::string(kSettingsFile), {}, WithoutSecrets(TextAsUtf8(text))});
    }
    for (std::string_view kind : kElementKindNames) {
        std::vector<ZipSource> part = FilesUnder(ctx.kit.Folder(kind), std::string(FolderOfKind(kind)));
        files.insert(files.end(), part.begin(), part.end());
    }

    std::string error;
    if (!WriteZip(archive, files, error)) return Failure(ctx, error);
    ctx.out << "Export written: " << Utf8(archive) << " (" << files.size() << " file(s)). "
            << "The app files are not included.\n";
    return 0;
}

int CmdImport(Context& ctx) {
    const std::vector<std::string>& args = ctx.options.positional;
    if (args.size() != 2) return Usage(ctx, "import needs the .zip file of an export");

    std::filesystem::path archive = Utf8ToPath(args[1]);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(archive, ec)) return Failure(ctx, "file not found: " + args[1]);

    std::vector<std::string> entries;
    std::string error;
    if (!platform::ListZip(archive, entries, error)) return Failure(ctx, error);
    std::string refusal = CheckArchiveListing(entries);
    if (!refusal.empty()) return Failure(ctx, refusal);
    if (std::find(entries.begin(), entries.end(), std::string(kExportMarker)) == entries.end()) {
        return Failure(ctx, "this file is not an ampify export");
    }
    for (const std::string& entry : entries) {
        if (!IsExportEntry(entry)) return Failure(ctx, "unexpected entry in an export: " + entry);
    }

    // The archive is unpacked into a scratch folder and checked there. The kit is not touched until everything passes.
    std::filesystem::path staging = platform::TemporaryFile("ampify-import");
    std::filesystem::create_directories(staging, ec);
    if (!platform::ExtractZip(archive, staging, error)) {
        std::filesystem::remove_all(staging, ec);
        return Failure(ctx, error);
    }

    struct Planned {
        std::string kind;
        std::string id;
        std::string version;
        std::filesystem::path source;
    };
    std::vector<Planned> planned;
    std::vector<std::string> problems;
    for (std::string_view kind : kElementKindNames) {
        std::filesystem::path folder = staging / FolderOfKind(kind);
        if (!std::filesystem::is_directory(folder, ec)) continue;
        for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string name = Utf8(entry.path().filename());
            if (name.empty() || name[0] == '.') continue;

            FolderValidation check = ValidateElementFolder(entry.path());
            if (!check.ok()) {
                for (const std::string& problem : check.errors) problems.push_back(name + " : " + problem);
                continue;
            }
            if (ToString(check.manifest->kind) != kind) {
                problems.push_back(name + ": the type does not match the folder " + std::string(FolderOfKind(kind)));
                continue;
            }
            planned.push_back({std::string(kind), check.manifest->id, check.manifest->version, entry.path()});
        }
    }

    const bool hasSettings = std::filesystem::is_regular_file(staging / kSettingsFile, ec);
    if (hasSettings) {
        Settings probe;
        if (!probe.Load(staging / kSettingsFile)) problems.push_back("unreadable settings.txt");
    }
    if (!problems.empty()) {
        std::filesystem::remove_all(staging, ec);
        ctx.err << "Import refused, nothing was written:\n";
        for (const std::string& problem : problems) ctx.err << "  - " << problem << "\n";
        return 1;
    }

    ctx.out << "Content of the export:\n";
    for (const Planned& item : planned) ctx.out << "  " << item.kind << " " << item.id << " " << item.version << "\n";
    if (hasSettings) ctx.out << "  settings (replace settings.txt)\n";
    if (planned.empty() && !hasSettings) ctx.out << "  nothing\n";

    if (ctx.options.dryRun) {
        std::filesystem::remove_all(staging, ec);
        ctx.out << "Dry run: nothing was written.\n";
        return 0;
    }
    if (!ctx.options.yes) {
        ctx.out << "Replace these elements and settings? (yes/no) " << std::flush;
        std::string answer;
        std::getline(ctx.in, answer);
        if (!IsYes(answer)) {
            std::filesystem::remove_all(staging, ec);
            ctx.out << "Import cancelled.\n";
            return 0;
        }
    }

    std::optional<std::string> snapshot = CreateBackup(ctx.kit, error);
    if (!snapshot) {
        std::filesystem::remove_all(staging, ec);
        return Failure(ctx, error);
    }
    for (const Planned& item : planned) {
        std::filesystem::remove_all(ctx.kit.Element(item.kind, item.id), ec);
        std::filesystem::create_directories(ctx.kit.Folder(item.kind), ec);
        if (!CopyTree(item.source, ctx.kit.Element(item.kind, item.id), error)) {
            std::filesystem::remove_all(staging, ec);
            return Failure(ctx, error + " (previous state backed up: " + *snapshot + ")");
        }
    }
    if (hasSettings) {
        std::string text;
        if (!ReadWholeFile(staging / kSettingsFile, text) || !ReplaceSettings(ctx, text, error)) {
            std::filesystem::remove_all(staging, ec);
            return Failure(ctx, "settings not imported (previous state backed up: " + *snapshot + ")");
        }
    }
    std::filesystem::remove_all(staging, ec);

    ctx.out << "Import done. Previous state backed up: " << *snapshot << ". Run ampify apply to apply it.\n";
    return 0;
}

}  // namespace ampify::cli
