#pragma once

// Shared by the command files of `ampify`. Not part of the portable API.

#include <cctype>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <optional>

#include "../core/base/settings.hpp"
#include "../core/base/text_util.hpp"
#include "catalog.hpp"
#include "commands.hpp"
#include "compile.hpp"
#include "element.hpp"
#include "kit.hpp"
#include "release.hpp"
#include "zip_writer.hpp"

namespace ampify::cli {

// Everything a command needs: the options, the kit, and the three streams.
struct Context {
    const Options& options;
    KitLayout kit;
    std::istream& in;
    std::ostream& out;
    std::ostream& err;
};

// Pads a table cell to `width` characters, not bytes, so accented names line up.
inline std::string Pad(std::string_view text, size_t width) {
    std::string cell(text);
    size_t characters = CodePointCount(text);
    if (characters < width) cell.append(width - characters, ' ');
    return cell;
}

// A path as UTF-8 text, the reverse of Utf8ToPath: command-line text is UTF-8.
std::string Utf8(const std::filesystem::path& path);

// Prints "ampify: <message>" on the error stream. Failure returns 1 and Usage returns 2.
int Failure(Context& ctx, const std::string& message);
int Usage(Context& ctx, const std::string& message);

bool LoadSettings(const Context& ctx, Settings& settings, std::string& error);
bool SaveSettings(const Context& ctx, const Settings& settings, std::string& error);

// Seconds since 1970.
inline std::int64_t NowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

inline std::string LocalTimeText(const char* format) {
    std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), format, &local);
    return buffer;
}

inline std::string ClockText() { return LocalTimeText("%H:%M:%S"); }

// True for the answers that mean yes: y, yes (spaces and case are ignored).
inline bool IsYes(std::string answer) {
    std::string lowered;
    for (char c : answer) {
        if (!std::isspace(static_cast<unsigned char>(c))) lowered += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lowered == "y" || lowered == "yes";
}

// Whole content of a file. False when it cannot be read.
inline bool ReadWholeFile(const std::filesystem::path& file, std::string& text) {
    std::optional<std::string> content = ampify::ReadWholeFile(file);
    if (!content) return false;
    text = std::move(*content);
    return true;
}

// Removes a file or a folder of work in progress. What cannot go is left for the next cleaning.
inline void RemoveQuietly(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
}

// Every regular file under `folder`, named `prefix/<path inside folder>` in the archive. Folders and files whose
// name starts with '.' are left out: they are work in progress or system files.
std::vector<ZipSource> FilesUnder(const std::filesystem::path& folder, const std::string& prefix);

// The files of an element's archive: those under its folder, without the archives of its earlier versions that
// `ampify build` left there under their default name, <id>-<version>.zip. tools/pack.py leaves out the same ones.
std::vector<ZipSource> ElementFiles(const std::filesystem::path& folder);

// CompileSources (compile.hpp) with the real program runner: for `build` and `dev`.
CompileOutcome CompileElementSources(const std::filesystem::path& folder, std::string& message);

// Commands in commands.cpp.
int CmdHelp(Context& ctx);
int CmdVersion(Context& ctx);
int CmdPath(Context& ctx);
int CmdConfig(Context& ctx);
int CmdList(Context& ctx);
int CmdKind(Context& ctx, std::string_view kind);
int CmdTheme(Context& ctx);
int CmdThemeImport(Context& ctx);  // theme_import.cpp: takes up a Spicetify theme (color.ini as is)
int CmdValidate(Context& ctx);
int CmdNew(Context& ctx);

// Commands in marketplace.cpp.
int CmdMarket(Context& ctx);
int CmdInstall(Context& ctx);
int CmdSing(Context& ctx);
int CmdRemove(Context& ctx);
int CmdUpdate(Context& ctx);
int CmdInstallKit(Context& ctx);
int CmdSpotifyGuard(Context& ctx);

// Downloads an https address with curl, or copies a file:// address. The caller has checked the address policy.
bool FetchTo(const std::string& url, const std::filesystem::path& destination, std::string& error, int maxSeconds = 0);

// Reads the catalogue given by --catalog, by catalog.url in the settings, or by default. A remote catalogue that
// cannot be downloaded or read falls back to the last copy that worked, and `kept` says so. Prints the problem and
// returns false on failure.
bool LoadCatalog(Context& ctx, Catalog& catalog, bool& local, bool* kept = nullptr);

// The GitHub address of the latest kit release, or of the release tagged v<version>.
std::string DefaultReleaseUrl(std::string_view version);

// Reads the release JSON at `source` (https:// or file://) and checks its version.
std::optional<ReleaseInfo> FetchRelease(Context& ctx, const std::string& source, std::string& error, int maxSeconds = 0);

// Downloads, checks and (with --apply) installs a kit release. `wanted` empty means the latest release, and only a
// newer one; otherwise the release at `source` must be that version, older or newer (install-kit).
int InstallKitRelease(Context& ctx, const std::string& source, const std::string& wanted);

// Commands in activation.cpp.
int CmdApply(Context& ctx);
int CmdLaunch(Context& ctx);
int CmdRestore(Context& ctx);
int CmdUninstall(Context& ctx);
int CmdBackup(Context& ctx);
int CmdWatch(Context& ctx);

// Writes active.txt and reload.txt from the current settings and kit. Prints what loads and what does not.
// Returns 0, or 1 when an enabled element cannot load. Used by apply, launch, watch and dev.
int ApplyNow(Context& ctx, const std::vector<std::string>& restarts = {});

// Asks a running kernel to apply a change at once, through reload.txt: "start <target>", "stop <target>", "rescan".
// A failure is only printed: the change still applies at the next start of Apple Music.
void RequestReload(Context& ctx, const std::vector<std::string>& lines);

// After the settings, the elements and what they saved were all replaced: every element of the kit starts again.
void ReloadEverything(Context& ctx);

// Commands in author.cpp: build, inspect, types.
int CmdBuild(Context& ctx);
int CmdInspect(Context& ctx);
int CmdTypes(Context& ctx);

// Command in publish.cpp: checks an element, then opens a pull request on the public catalog.
int CmdPublish(Context& ctx);

// The TypeScript declarations that `ampify types` writes (sdk_types.cpp).
std::string_view AmpifyDeclarations();

// Commands in develop.cpp: dev and logs.
int CmdDev(Context& ctx);
int CmdLogs(Context& ctx);

// The *.log files of the journal folder, sorted by name. Empty when the kernel has not run yet (develop.cpp).
std::vector<std::filesystem::path> JournalFiles(const KitLayout& kit);

// Commands in maintenance.cpp: devtools, versions, and the notice about a new kit release.
int CmdDevtools(Context& ctx);
int CmdVersions(Context& ctx);

// ampify notice safe-mode | version <Apple Music version>: the Windows notification that tells why Ampify stayed off
// for this start (src/core/kit/off_notice.hpp). The launcher starts it, once per cause. For a version it first looks for
// a newer list of tested versions, and says so when the list now has it. --dry-run prints the text instead.
int CmdNotice(Context& ctx);
int CmdInspectTree(Context& ctx);
int CmdConfigDir(Context& ctx);

// With check_kit_update = 1: prints one line on the error stream when a newer kit release exists. The answer is
// kept in cache\kit-update.txt and asked again at most once a day. Never fails the command.
void NotifyKitUpdate(Context& ctx);

// ampify update --auto, which the background launcher runs while Apple Music is closed. Follows kit_update: installs
// a newer release on its own (auto), once its notification is clicked (ask, cache\update-offer.txt), or does
// nothing (off). At most one look a day (cache\auto-update.txt); a look that finds no network is made again
// within two minutes, and a failed install on the launcher's next run.
int CmdAutoUpdate(Context& ctx);

// Brings every installed element to its catalog version, keeping its settings and whether it is on. A version that
// asks for a permission the installed one did not have is left for the Marketplace. Returns how many were updated,
// or nullopt when the catalog could not be read, the copy kept from an earlier day included.
std::optional<int> UpdateInstalledElements(Context& ctx);

// Commands in diagnose.cpp.
int CmdDoctor(Context& ctx);

// Commands in report.cpp: a zip of the state and the logs, anonymised, to attach to an issue.
int CmdReport(Context& ctx);

// Commands in test_runner.cpp.
int CmdTest(Context& ctx);

// The texts of `ampify new` still in a manifest, each with what to do about it. build and publish refuse an element
// that keeps one: a starter is meant to be changed before it is shared. Empty when none is left.
std::vector<std::string> StarterLeftovers(const ElementInfo& manifest);

// Commands in transfer.cpp: profile, export and import.
int CmdProfile(Context& ctx);
int CmdExport(Context& ctx);
int CmdImport(Context& ctx);

}  // namespace ampify::cli
