#pragma once

// The few things that differ between Windows and Linux: where the kit lives, how a program is started, and
// which tools unpack a zip. Everything else in the command line is portable.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../core/audio/audio_share.hpp"

namespace ampify::platform {

// Called once at startup. Returns the arguments as UTF-8. On Windows it also switches the console to UTF-8.
std::vector<std::string> Initialize(int argc, char** argv);

// %USERPROFILE%\Ampify on Windows, $HOME/Ampify elsewhere.
std::filesystem::path DefaultKitDirectory();

// The folder that holds ampify itself. The launcher and the updater are looked for next to it.
std::filesystem::path ExecutableDirectory();

// Runs a program with these arguments (UTF-8), without a shell, and waits for it. Returns its exit code, or -1 when
// it cannot start or a file given for its input or output cannot be opened. When `stdoutFile` is not empty, standard
// output goes there; when `folder` is not empty, the program runs in it; when `stdinFile` is not empty, the program
// reads it as standard input.
int Run(const std::vector<std::string>& command, const std::filesystem::path& stdoutFile = {},
        const std::filesystem::path& folder = {}, const std::filesystem::path& stdinFile = {});

// True when the command runs and exits with 0. Its output is discarded. Used by `ampify doctor` on tar, unzip and curl.
bool ToolWorks(const std::vector<std::string>& command);

// Starts a program and does not wait for it. Returns false when it cannot start.
bool StartDetached(const std::vector<std::string>& command);

// True while a process with this image name runs. Systems without the check always answer false.
bool IsProcessRunning(const std::string& imageName);

// The pointer's place on the screen, in pixels (`ampify devtools pick`). False where it cannot be read.
bool CursorPosition(int& x, int& y);

// The version Settings > Apps shows for the installed kit, after an update replaced its files. Only the entry the
// installer made is changed. False where there is none (and on systems without one).
bool SetInstalledVersion(const std::string& version);

// Ends every process with this image name and waits for them a moment. True when none is left. Systems without the
// check answer true.
bool EndProcesses(const std::string& imageName);

// A name for a temporary file that does not exist yet. The caller creates and removes it.
std::filesystem::path TemporaryFile(const std::string& stem);

// Entries of a .zip archive, as the archive stores them. Ampify's own archives (the catalog's, an export) are read here,
// by ExtractZip too; any other zip is given to tar or unzip.
bool ListZip(const std::filesystem::path& archive, std::vector<std::string>& entries, std::string& error);

// Unpacks a .zip into `destination`, which must exist and be empty. Existing files are never overwritten.
bool ExtractZip(const std::filesystem::path& archive, const std::filesystem::path& destination, std::string& error);

// Downloads an https:// address with curl, which ships with Windows 10 and later. Redirects must stay https.
// `maxSeconds` above 0 gives up after that many seconds (used by the background check for a new kit release).
// `quiet` keeps curl's own message off the error stream; `error` has the reason all the same.
bool DownloadHttps(const std::string& url, const std::filesystem::path& destination, std::string& error,
                   int maxSeconds = 0, bool quiet = false);

// The `count` bytes of an https:// address from byte `first` on, as DownloadHttps. A server that answers with more
// than those bytes (one that ignores the range and sends the whole file) is cut off.
bool DownloadHttpsRange(const std::string& url, std::uint64_t first, std::uint64_t count,
                        const std::filesystem::path& destination, std::string& error, int maxSeconds = 0);

// The compute capability (major, minor) of the first NVIDIA card, asked of the CUDA runtime library `cudart`.
// Nothing when it cannot load or finds no card, and on systems without one.
std::optional<std::pair<int, int>> CudaCapability(const std::filesystem::path& cudart);

// What Ampify.audio.sing asked and what Sing answers, read from Apple Music's audio block while it runs. False when
// Apple Music does not run, or on systems without it.
bool ReadSingLive(audio::SingRequest& request, audio::SingStatus& status);

// Waits for this process to end, then stops a Spotify that Ampify.spotify left playing unheard. Nothing outside Windows.
void GuardSpotify(unsigned long process);

// The folder of the installed Apple Music package (under C:\Program Files\WindowsApps), read-only. Nothing when
// Apple Music is not installed, and always nothing outside Windows.
std::optional<std::filesystem::path> AppPackageFolder();

// The preferences file Apple Music writes (a binary plist):
// %LOCALAPPDATA%\Packages\<family>\LocalCache\Roaming\Apple Computer\Preferences\AMPLibraryAgent.exe.plist.
// Nothing outside Windows. The file itself may not exist yet.
std::optional<std::filesystem::path> AppPreferencesFile();

// The command that opens a folder in the file manager: explorer.exe on Windows, xdg-open elsewhere.
std::vector<std::string> OpenFolderCommand(const std::filesystem::path& folder);

// Ampify loading with Apple Music each time it starts: on Windows, the background launcher started at sign-in
// (src/win/system/background.hpp). Elsewhere it does not exist, and `supported` is false.
struct AutoStart {
    bool supported = false;
    bool registered = false;  // started at each sign-in
    bool running = false;     // running in this session
};
AutoStart AutoStartState();

// Turns it on: `launcher` starts now and at each sign-in. False with the reason in `error`.
bool EnableAutoStart(const std::filesystem::path& launcher, std::string& error);

// Turns it off: the background launcher stops and no longer starts at sign-in. False with the reason in `error`.
bool DisableAutoStart(std::string& error);

// Stops the background launcher and starts `launcher` in its place, the sign-in entry untouched (after an update).
bool RestartAutoStart(const std::filesystem::path& launcher, std::string& error);

// What the standard output can show: colours (a console that understands ANSI sequences, which Windows is asked to
// turn on), and the marks of Ampify's steps (the font of Windows Terminal, or a UTF-8 terminal elsewhere).
struct TerminalLook {
    bool colour = false;
    bool unicode = false;
};
TerminalLook PrepareTerminal();

// The user's locale, such as "fr-FR" (Windows) or the LANG variable elsewhere; "en" when nothing says.
std::string UserLocale();

// What the kernel reads to pick a scheme (theme.scheme = auto, theme.schedule): Windows apps in dark mode, and the local
// time in minutes from midnight. Light and midnight where there is no such setting.
bool SystemUsesDarkMode();
int LocalMinute();

// A Windows contrast theme is on: the kernel then puts no theme or snippet on. Never where there is no such thing.
bool SystemUsesHighContrast();

// A notification of a few seconds near the clock (a balloon of a notification area icon that goes away after it).
// Nothing on systems without one.
void ShowNotice(const std::string& title, const std::string& text);

// The same notification, which offers something: true when the person clicks it within `waitMs` (also from the
// notification centre), false when it is left alone, nothing when it could not be shown (the notification area is not
// ready yet, or the system has none). Nothing waits on the person: no window, no focus taken.
std::optional<bool> OfferNotice(const std::string& title, const std::string& text, unsigned long waitMs);

// The image names of the running processes (`ampify doctor`: programs known to crash Apple Music). Empty where they
// cannot be listed, and always outside Windows.
std::vector<std::string> RunningProcessNames();

// What `ampify doctor` reads about Apple Music's surroundings on Windows, nothing elsewhere: the installed package's
// version, the Program Files folder (3Dconnexion's settings), and the folder of crash dumps (%LOCALAPPDATA%\CrashDumps).
std::optional<std::string> AppPackageVersion();
std::optional<std::filesystem::path> ProgramFilesFolder();
std::optional<std::filesystem::path> CrashDumpsFolder();

// True when `directory` is the folder the installer puts Ampify in. Only that copy turns the automatic start on, so
// a build folder or an extracted zip never registers itself at sign-in.
bool IsInstallDirectory(const std::filesystem::path& directory);

// The folder the installer puts Ampify in (%LOCALAPPDATA%\Programs\Ampify). Empty where Ampify does not install.
std::filesystem::path InstallDirectory();

}  // namespace ampify::platform
