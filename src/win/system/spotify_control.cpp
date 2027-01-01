#include <windows.h>
#undef GetCurrentTime

#include "spotify_control.hpp"

#include <objbase.h>
#include <shlobj.h>

#include <filesystem>
#include <functional>
#include <utility>

#include "../audio/app_mute.hpp"
#include "kit_command.hpp"
#include "release_facts.hpp"
#include "win_common.hpp"

namespace ampify::win {

namespace {

using Clock = std::chrono::steady_clock;

constexpr wchar_t kSpotify[] = L"Spotify.exe";
constexpr wchar_t kCommandLine[] = L"spotify_cli.exe";
constexpr wchar_t kAppleMusic[] = L"AppleMusic.exe";
constexpr DWORD kAnswerLimitMs = 8000;
constexpr DWORD kPipeBytes = 256 * 1024;  // more than any answer: the program never waits for a reader
constexpr auto kLookSoon = std::chrono::milliseconds(15);   // while a sound may start
constexpr auto kLookLater = std::chrono::milliseconds(500);
constexpr auto kSoundStartsWithin = std::chrono::seconds(3);
constexpr auto kFade = std::chrono::milliseconds(600);  // what Spotify still plays after a pause
// For a Spotify closed before Apple Music was: Windows silences it again when it opens. Not longer, since the program that
// waits is ampify.exe, which an uninstall has to remove.
constexpr auto kGuardWaits = std::chrono::minutes(5);

// The command line of Spotify: beside the app its installer puts there, or the alias of the one from the Microsoft Store.
std::filesystem::path CommandLineProgram() {
    std::error_code error;
    for (const std::filesystem::path& folder : {KnownFolder(FOLDERID_RoamingAppData) / L"Spotify",
                                                KnownFolder(FOLDERID_LocalAppData) / L"Microsoft" / L"WindowsApps"}) {
        // The alias is a link only Windows follows: symlink_status sees it, exists does not.
        const std::filesystem::path program = folder / kCommandLine;
        if (std::filesystem::symlink_status(program, error).type() != std::filesystem::file_type::not_found && !error) return program;
    }
    return {};
}

struct Answer {
    int code = -1;
    std::string out;
};

// NUL, for a program that reads and writes nothing of ours.
HANDLE OpenNothing() {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    return CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
}

// Runs it with no window. `goesOn` is asked again and again until it ends; false gives up on it.
Answer RunCommandLine(const std::vector<std::string>& arguments, const std::function<bool()>& goesOn) {
    Answer answer;
    const std::filesystem::path program = CommandLineProgram();
    if (program.empty()) return answer;
    std::wstring line = QuoteArgument(program.wstring());
    for (const std::string& argument : arguments) line += L" " + QuoteArgument(FromUtf8(argument));

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, kPipeBytes)) return answer;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    HANDLE nothing = OpenNothing();
    HANDLE process = StartCommand(program, line, nothing, write, nothing);
    CloseHandle(write);
    if (nothing != INVALID_HANDLE_VALUE) CloseHandle(nothing);
    if (process) {
        const ULONGLONG limit = GetTickCount64() + kAnswerLimitMs;
        DWORD state = WAIT_TIMEOUT;
        while (state == WAIT_TIMEOUT && GetTickCount64() < limit && goesOn()) {
            state = WaitForSingleObject(process, static_cast<DWORD>(kLookSoon.count()));
        }
        DWORD code = 1;
        if (state == WAIT_OBJECT_0 && GetExitCodeProcess(process, &code)) {
            answer.code = static_cast<int>(code);
        } else {
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 1000);
        }
        CloseHandle(process);
        if (answer.code >= 0) answer.out = ReadWaitingOutput(read);
    }
    CloseHandle(read);
    return answer;
}

}  // namespace

SpotifyControl::SpotifyControl(Journal& journal) : m_journal(journal) {}

SpotifyControl::~SpotifyControl() {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_ending = true;
        m_wake.notify_all();
    }
    if (m_thread.joinable()) m_thread.join();
}

SpotifyControl::Caller SpotifyControl::CallerOf(const std::string& owner, Done done) {
    return {owner, m_generation[owner], std::move(done)};
}

void SpotifyControl::Wake() {
    if (!m_thread.joinable()) m_thread = std::thread([this] { Loop(); });
    m_wake.notify_all();
}

void SpotifyControl::RunSpotify(const std::string& owner, std::vector<std::string> arguments, Done done) {
    std::lock_guard<std::mutex> guard(m_lock);
    m_commands.push_back({std::move(arguments), CallerOf(owner, std::move(done))});
    Wake();
}

void SpotifyControl::MuteSpotify(const std::string& owner, bool muted, Done done) {
    std::optional<Caller> replaced;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_wanted && !m_told) replaced = std::move(m_wanted->caller);
        m_wanted = Wanted{muted, CallerOf(owner, std::move(done))};
        m_told = false;
        m_letGo = false;  // what this one wants replaces what the one before left
        Wake();
    }
    if (replaced) Report(*replaced, 1, "");
}

void SpotifyControl::Forget(const std::string& owner) {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_generation[owner]++;
        std::erase_if(m_commands, [&](const Command& command) { return command.caller.owner == owner; });
        if (m_wanted && m_wanted->muted && m_wanted->caller.owner == owner) {
            m_letGo = true;
            Wake();
        }
    }
    std::lock_guard<std::mutex> ended(m_reporting);
}

void SpotifyControl::Report(const Caller& caller, int code, const std::string& out) {
    if (!caller.done) return;
    std::lock_guard<std::mutex> reporting(m_reporting);
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_generation[caller.owner] != caller.generation) return;
    }
    try {
        caller.done(code, out);
    } catch (...) {
        // The callback threw: nothing may escape this thread.
    }
}

// Spotify is heard, or not, as asked. Once heard again there is nothing left to hold.
void SpotifyControl::HoldSound() {
    std::optional<Caller> asked;
    bool muted = false;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (!m_wanted) return;
        muted = m_wanted->muted;
    }
    if (muted) StartGuard();
    const AppSounds sounds = SetAppMuted(kSpotify, muted);
    if (sounds.count == 0) return;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (!m_wanted || m_wanted->muted != muted) return;  // another call came in meanwhile
        if (!m_told) asked = m_wanted->caller;
        m_told = true;
        if (sounds.muted == sounds.count || !muted) m_soonUntil = {};
        if (!muted) m_wanted.reset();
    }
    if (!muted) StopGuard();
    if (asked) Report(*asked, 0, "");
}

// The element that silenced Spotify is gone: Spotify stops, then is heard again.
void SpotifyControl::LetGo() {
    RunCommandLine({"pause"}, [this] { return !m_ending; });
    std::unique_lock<std::mutex> guard(m_lock);
    m_wake.wait_for(guard, kFade, [this] { return m_ending.load(); });
    if (m_ending || !m_letGo) return;
    m_letGo = false;
    m_wanted = Wanted{};
    m_told = true;
}

void SpotifyControl::Loop() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::unique_lock<std::mutex> guard(m_lock);
    while (!m_ending) {
        if (m_letGo) {
            guard.unlock();
            LetGo();
            guard.lock();
            continue;
        }
        if (!m_commands.empty()) {
            const Command command = std::move(m_commands.front());
            m_commands.pop_front();
            const std::string& action = command.arguments.front();
            const bool starts = action == "play" || action == "resume";
            guard.unlock();
            const Answer answer = RunCommandLine(command.arguments, [this] {
                HoldSound();
                return !m_ending;
            });
            if (answer.code != 0) m_journal.Write("Spotify: " + action + " did not work (code " + std::to_string(answer.code) + ")");
            Report(command.caller, answer.code, answer.out);
            guard.lock();
            if (starts) m_soonUntil = Clock::now() + kSoundStartsWithin;
            continue;
        }
        if (!m_wanted) {
            m_wake.wait(guard, [this] { return m_ending || m_wanted || !m_commands.empty(); });
            continue;
        }
        guard.unlock();
        HoldSound();
        guard.lock();
        const auto next = Clock::now() < m_soonUntil ? kLookSoon : kLookLater;
        m_wake.wait_for(guard, next, [this] { return m_ending || m_letGo || !m_commands.empty(); });
    }
    // Apple Music is closing: a Spotify still silent, or not heard again yet, is left to the guard.
    if (!m_wanted) StopGuard();
    guard.unlock();
    if (SUCCEEDED(com)) CoUninitialize();
}

void SpotifyControl::StartGuard() {
    if (m_guard) return;
    const std::filesystem::path program = KernelFolder() / kCliFile;
    std::wstring line = QuoteArgument(program.wstring()) + L" spotify-guard " + std::to_wstring(GetCurrentProcessId());
    HANDLE nothing = OpenNothing();
    m_guard = StartCommand(program, line, nothing, nothing, nothing);
    if (!m_guard) {
        m_journal.Write("Spotify: nothing watches over it if Apple Music ends (error " + std::to_string(GetLastError()) + ")");
        m_guard = INVALID_HANDLE_VALUE;  // not tried again at each look
    }
    if (nothing != INVALID_HANDLE_VALUE) CloseHandle(nothing);
}

void SpotifyControl::StopGuard() {
    if (m_guard && m_guard != INVALID_HANDLE_VALUE) {
        TerminateProcess(m_guard, 0);
        CloseHandle(m_guard);
    }
    m_guard = nullptr;
}

void GuardSpotify(unsigned long process) {
    HANDLE watched = OpenProcess(SYNCHRONIZE, FALSE, process);
    if (!watched) return;
    WaitForSingleObject(watched, INFINITE);
    CloseHandle(watched);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto until = Clock::now() + kGuardWaits;
    AppSounds sounds = ReadAppSounds(kSpotify);
    while (sounds.count == 0 && Clock::now() < until) {
        std::this_thread::sleep_for(kLookLater);
        if (!ProcessIdsNamed(kAppleMusic).empty()) break;  // what it follows is its own affair again
        sounds = ReadAppSounds(kSpotify);
    }
    if (sounds.muted > 0) {
        RunCommandLine({"pause"}, [] { return true; });
        std::this_thread::sleep_for(kFade);
        SetAppMuted(kSpotify, false);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

}  // namespace ampify::win
