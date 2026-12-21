// Windows side of platform.hpp. Programs are started with CreateProcessW, never through cmd.exe, so a path or a
// URL with quotes or ampersands cannot run anything else.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

#include "../core/base/text_util.hpp"
#include "../core/kit/apple_music.hpp"
#include "../core/kit/kit_layout.hpp"
#include "../win/system/background.hpp"
#include "../win/system/package.hpp"
#include "../win/system/win_common.hpp"
#include "platform.hpp"

namespace ampify::platform {

namespace {

using win::FromUtf8;
using win::ToUtf8;

std::wstring CommandLineOf(const std::vector<std::string>& command) {
    std::wstring line;
    for (const std::string& part : command) {
        if (!line.empty()) line += L' ';
        line += win::QuoteArgument(FromUtf8(part));
    }
    return line;
}

}  // namespace

std::vector<std::string> Initialize(int, char**) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    int count = 0;
    LPWSTR* parts = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> arguments;
    if (parts == nullptr) return arguments;
    for (int i = 0; i < count; i++) arguments.push_back(ToUtf8(parts[i]));
    LocalFree(parts);
    return arguments;
}

std::filesystem::path DefaultKitDirectory() {
    const wchar_t* profile = _wgetenv(L"USERPROFILE");
    if (profile == nullptr || *profile == L'\0') return std::filesystem::current_path() / kKitFolderName;
    return std::filesystem::path(profile) / kKitFolderName;
}

std::filesystem::path ExecutableDirectory() {
    wchar_t buffer[MAX_PATH * 4];
    DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer)) return std::filesystem::current_path();
    return std::filesystem::path(std::wstring(buffer, length)).parent_path();
}

namespace {

// The program found on the PATH alone; empty when it is not there.
std::filesystem::path OnPath(const std::filesystem::path& program) {
    const DWORD size = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (size == 0) return {};
    std::wstring folders(size, L'\0');
    folders.resize(GetEnvironmentVariableW(L"PATH", folders.data(), size));
    std::wstring found(32768, L'\0');  // the longest path Windows gives
    const DWORD length = SearchPathW(folders.c_str(), program.c_str(), L".exe", static_cast<DWORD>(found.size()),
                                     found.data(), nullptr);
    if (length == 0 || length >= found.size()) return {};
    found.resize(length);
    return found;
}

// The command with the full path of its program: Windows' own (curl.exe, tar.exe, explorer.exe), else the one on the
// PATH (gh, node). By its bare name, Windows would first take one of that name from the folder the user is in, such as
// a theme just downloaded.
std::vector<std::string> WithWindowsProgram(std::vector<std::string> command) {
    const std::filesystem::path program = Utf8ToPath(command.front());
    if (program.has_parent_path()) return command;
    for (const KNOWNFOLDERID& id : {FOLDERID_System, FOLDERID_Windows}) {
        const std::filesystem::path folder = win::KnownFolder(id);
        std::error_code ec;
        if (folder.empty() || !std::filesystem::is_regular_file(folder / program, ec)) continue;
        command.front() = ToUtf8((folder / program).wstring());
        return command;
    }
    std::filesystem::path found = OnPath(program);
    // Not there: a path where it is not, so that the start fails instead of looking in the current folder.
    if (found.empty()) found = win::KnownFolder(FOLDERID_System) / program;
    command.front() = ToUtf8(found.wstring());
    return command;
}

}  // namespace

int Run(const std::vector<std::string>& command, const std::filesystem::path& stdoutFile,
        const std::filesystem::path& folder, const std::filesystem::path& stdinFile) {
    if (command.empty()) return -1;

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);

    SECURITY_ATTRIBUTES inheritable{sizeof(inheritable), nullptr, TRUE};
    HANDLE input = nullptr;
    if (!stdinFile.empty()) {
        // Shared as tar shared it when it opened the file itself: a browser or a sync client may still hold it.
        input = CreateFileW(stdinFile.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            &inheritable, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (input == INVALID_HANDLE_VALUE) return -1;
        startup.hStdInput = input;
    }
    HANDLE output = nullptr;
    if (!stdoutFile.empty()) {
        output = CreateFileW(stdoutFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
        if (output == INVALID_HANDLE_VALUE) {
            if (input) CloseHandle(input);
            return -1;
        }
        startup.hStdOutput = output;
    }

    std::wstring line = CommandLineOf(WithWindowsProgram(command));
    std::vector<wchar_t> buffer(line.begin(), line.end());
    buffer.push_back(L'\0');

    PROCESS_INFORMATION process{};
    BOOL created = CreateProcessW(nullptr, buffer.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                  folder.empty() ? nullptr : folder.c_str(), &startup, &process);
    if (input) CloseHandle(input);
    if (output) CloseHandle(output);
    if (!created) return -1;

    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

bool StartDetached(const std::vector<std::string>& command) {
    if (command.empty()) return false;
    return win::StartProcess(nullptr, CommandLineOf(WithWindowsProgram(command)), CREATE_NEW_PROCESS_GROUP);
}

std::optional<std::filesystem::path> AppPackageFolder() {
    std::wstring family = FromUtf8(kPackageFamilyName);
    std::optional<launcher::InstalledPackage> package = launcher::FindInstalledPackage(family.c_str());
    if (!package) return std::nullopt;
    return package->directory;
}

std::optional<std::filesystem::path> AppPreferencesFile() {
    const wchar_t* local = _wgetenv(L"LOCALAPPDATA");
    if (local == nullptr || *local == L'\0') return std::nullopt;
    return std::filesystem::path(local) / L"Packages" / FromUtf8(kPackageFamilyName) / L"LocalCache" /
           L"Roaming" / L"Apple Computer" / L"Preferences" / FromUtf8(std::string(kLibraryAgentImage) + ".plist");
}

std::vector<std::string> OpenFolderCommand(const std::filesystem::path& folder) {
    return {"explorer.exe", ToUtf8(folder.wstring())};
}

std::vector<std::string> RunningProcessNames() {
    return win::RunningImageNames();
}

std::optional<std::string> AppPackageVersion() {
    std::wstring family = FromUtf8(kPackageFamilyName);
    std::optional<launcher::InstalledPackage> package = launcher::FindInstalledPackage(family.c_str());
    if (!package) return std::nullopt;
    std::string version = AppleMusicVersion(ToUtf8(package->fullName));
    return version.empty() ? std::nullopt : std::optional<std::string>(version);
}

std::optional<std::filesystem::path> ProgramFilesFolder() {
    std::filesystem::path folder = win::KnownFolder(FOLDERID_ProgramFiles);
    return folder.empty() ? std::nullopt : std::optional<std::filesystem::path>(folder);
}

std::optional<std::filesystem::path> CrashDumpsFolder() {
    const wchar_t* local = _wgetenv(L"LOCALAPPDATA");
    if (local == nullptr || *local == L'\0') return std::nullopt;
    return std::filesystem::path(local) / L"CrashDumps";
}

bool IsProcessRunning(const std::string& imageName) {
    std::filesystem::path listing = TemporaryFile("ampify-tasklist");
    int code = Run({"tasklist.exe", "/FI", "IMAGENAME eq " + imageName, "/NH"}, listing);
    bool running = false;
    if (code == 0) {
        std::ifstream in(listing, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        running = text.find(imageName) != std::string::npos;
    }
    std::error_code ec;
    std::filesystem::remove(listing, ec);
    return running;
}

bool CursorPosition(int& x, int& y) {
    // Apple Music reads the place in physical pixels: a process that is not DPI aware would get scaled ones on a screen
    // set above 100 %. Refused (and harmless) when the process already has an awareness.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    POINT point{};
    if (!GetCursorPos(&point)) return false;
    x = static_cast<int>(point.x);
    y = static_cast<int>(point.y);
    return true;
}

AutoStart AutoStartState() {
    return AutoStart{true, win::BackgroundRegistered(), win::BackgroundRunning()};
}

bool EnableAutoStart(const std::filesystem::path& launcher, std::string& error) {
    if (!win::RegisterBackground(launcher)) {
        error = "Windows refused the sign-in entry (HKCU\\...\\Run)";
        return false;
    }
    if (!win::StartBackground(launcher)) {
        error = "cannot start " + ToUtf8(launcher.wstring());
        return false;
    }
    return true;
}

bool DisableAutoStart(std::string& error) {
    if (!win::UnregisterBackground()) {
        error = "Windows refused to remove the sign-in entry (HKCU\\...\\Run) or Apple Music's start setting "
                "(HKCU\\...\\PackagesDebug)";
        return false;
    }
    if (!win::StopBackground()) {
        error = "the background launcher did not stop";
        return false;
    }
    return true;
}

bool RestartAutoStart(const std::filesystem::path& launcher, std::string& error) {
    if (!win::StopBackground()) {
        error = "the background launcher did not stop";
        return false;
    }
    if (!win::StartBackground(launcher)) {
        error = "cannot start " + ToUtf8(launcher.wstring());
        return false;
    }
    return true;
}

bool IsInstallDirectory(const std::filesystem::path& directory) {
    std::error_code ec;
    return std::filesystem::equivalent(directory, win::InstallDirectory(), ec);
}

std::filesystem::path InstallDirectory() { return win::InstallDirectory(); }

TerminalLook PrepareTerminal() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (out == INVALID_HANDLE_VALUE || !GetConsoleMode(out, &mode)) return {};  // a pipe or a file
    if (!(mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) && !SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        return {};  // a console from before Windows 10
    }
    // The classic console's font has no braille nor tick: the marks stay plain ASCII there.
    bool unicode = _wgetenv(L"WT_SESSION") != nullptr || _wgetenv(L"TERM_PROGRAM") != nullptr;
    return {true, unicode};
}

bool SetInstalledVersion(const std::string& version) {
    return win::SetDisplayVersion(FromUtf8(kUninstallKey), FromUtf8(version));
}

bool EndProcesses(const std::string& imageName) {
    constexpr DWORD kEndWaitMs = 5000;
    for (DWORD id : win::ProcessIdsNamed(FromUtf8(imageName).c_str())) {
        HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, id);
        if (!process) continue;
        if (TerminateProcess(process, 1)) WaitForSingleObject(process, kEndWaitMs);
        CloseHandle(process);
    }
    return win::ProcessIdsNamed(FromUtf8(imageName).c_str()).empty();
}

std::string UserLocale() {
    return win::UserLocaleName();
}

bool SystemUsesDarkMode() {
    return win::SystemUsesDarkMode();
}

int LocalMinute() {
    return win::LocalMinute();
}

namespace {

constexpr UINT kNoticeMessage = WM_APP + 1;  // what the shell sends about the notification (a click, its end)

// Handles the shell's messages until `waitMs` has passed or the person clicks the notification.
bool WaitForClick(DWORD waitMs) {
    ULONGLONG deadline = GetTickCount64() + waitMs;
    while (true) {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(deadline - now), QS_ALLINPUT);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == kNoticeMessage && message.lParam == NIN_BALLOONUSERCLICK) return true;
            DispatchMessageW(&message);
        }
    }
}

// Shows the balloon of a notification area icon that lives as long as this call: the notification goes with the icon,
// so the icon stays for the whole of `waitMs`. Returns whether the person clicked the notification meanwhile, or nothing
// when it could not be shown (the notification area is not ready yet, right after sign-in).
std::optional<bool> Balloon(const std::string& title, const std::string& text, DWORD waitMs) {
    // Without an id of its own, a balloon from a console run is filed under the console's program (PowerShell), which
    // then shows Ampify's logo on its own notifications. Windows shows this id as the notification's header.
    SetCurrentProcessExplicitAppUserModelID(L"Ampify");
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof windowClass;
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = L"AmpifyUpdateNotice";
    RegisterClassExW(&windowClass);
    HWND window = CreateWindowExW(0, windowClass.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance,
                                  nullptr);
    if (!window) return std::nullopt;
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof icon;
    icon.hWnd = window;
    icon.uID = 1;
    icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    icon.uCallbackMessage = kNoticeMessage;
    icon.hIcon = win::AmpifyIcon(false);
    wcsncpy_s(icon.szTip, L"Ampify", _TRUNCATE);
    std::optional<bool> clicked;
    if (Shell_NotifyIconW(NIM_ADD, &icon)) {
        // The balloon goes in a second call, on an icon the shell already shows.
        icon.uFlags = NIF_INFO;
        icon.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
        icon.hBalloonIcon = win::AmpifyIcon(true);
        wcsncpy_s(icon.szInfoTitle, FromUtf8(title).c_str(), _TRUNCATE);
        wcsncpy_s(icon.szInfo, FromUtf8(text).c_str(), _TRUNCATE);
        Shell_NotifyIconW(NIM_MODIFY, &icon);
        clicked = WaitForClick(waitMs);
        Shell_NotifyIconW(NIM_DELETE, &icon);
    }
    DestroyWindow(window);
    return clicked;
}

}  // namespace

void ShowNotice(const std::string& title, const std::string& text) {
    // Windows shows the balloon as a notification; the icon must stay a moment, or the notification goes with it.
    constexpr DWORD kNoticeShownMs = 8000;
    Balloon(title, text, kNoticeShownMs);
}

std::optional<bool> OfferNotice(const std::string& title, const std::string& text, unsigned long waitMs) {
    // The notification moves to the notification centre after a few seconds: the icon stays for the whole wait, so a
    // click there still counts.
    return Balloon(title, text, waitMs);
}

// cudart's own constants: cudaDevAttrComputeCapabilityMajor and Minor.
constexpr int kCapabilityMajor = 75;
constexpr int kCapabilityMinor = 76;

std::optional<std::pair<int, int>> CudaCapability(const std::filesystem::path& cudart) {
    using GetAttribute = int(__stdcall*)(int*, int, int);
    HMODULE library = LoadLibraryExW(cudart.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!library) return std::nullopt;
    auto get = reinterpret_cast<GetAttribute>(GetProcAddress(library, "cudaDeviceGetAttribute"));
    int major = 0;
    int minor = 0;
    const bool read = get && get(&major, kCapabilityMajor, 0) == 0 && get(&minor, kCapabilityMinor, 0) == 0;
    FreeLibrary(library);
    if (!read || major <= 0) return std::nullopt;
    return std::pair{major, minor};
}

bool ReadSingLive(audio::SingRequest& request, audio::SingStatus& status) {
    const std::wstring name = L"Local\\Ampify.Audio." + std::to_wstring(audio::SharedAudio::kLayout);
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
    if (!mapping) return false;
    const auto* block = static_cast<const audio::SharedAudio*>(
        MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(audio::SharedAudio)));
    const bool read = block && audio::ReadSingRequest(*block, request) && audio::ReadSingStatus(*block, status);
    if (block) UnmapViewOfFile(block);
    CloseHandle(mapping);
    return read;
}

}  // namespace ampify::platform
