// Windows only: the helpers of src/win/system/win_common.cpp that the launcher, the installer and ampify share.
#include <windows.h>
#include <shellapi.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>

#include "../../src/win/system/background.hpp"
#include "../../src/win/system/win_common.hpp"
#include "../test.hpp"

// A function-local static object is destroyed while the process exits, after XAML has shut down: releasing a XAML
// reference there crashes Apple Music on every close. State that may hold XAML lives behind `new` and is never
// destroyed (topbar_search.cpp, lcd_links.cpp). The listed types hold no XAML reference.
TEST_CASE(WinSources_NoStaticObjectIsDestroyedAtProcessExit) {
    namespace fs = std::filesystem;
    const std::set<std::string> plain = {"MfApi", "DrawApi"};
    const std::regex local(R"(^\s+static ([A-Z]\w*) \w+(\{\})?;)");
    int scanned = 0;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(fs::path(AMPIFY_SOURCE_DIR) / "src" / "win")) {
        if (entry.path().extension() != ".cpp") continue;
        scanned++;
        std::ifstream file(entry.path());
        std::string line;
        std::smatch match;
        while (std::getline(file, line)) {
            if (!std::regex_search(line, match, local) || plain.count(match[1].str())) continue;
            ampify::test::ReportFailure(entry.path().filename().string().c_str(), 0, "destroyed at exit: " + line);
        }
    }
    CHECK(scanned > 20);
}

// Apple's windows, their handles, Windows' motion setting and the HRESULT text each have one home (xaml_chrome.cpp,
// win_common.cpp): a module that finds them its own way drifts from the others when Apple or the rule changes.
TEST_CASE(WinSources_ReachAppleWindowsThroughTheChromeKit) {
    namespace fs = std::filesystem;
    const std::regex own(
        R"re(L"(MainWindow|MiniPlayerWindow|FullScreenPlayerWindow)"|AppWindow\(\)\.Id\(\)\.Value|AnimationsEnabled\(\)|"0x%08l?X")re");
    const std::set<std::string> home = {"xaml_chrome.cpp", "win_common.cpp"};
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(fs::path(AMPIFY_SOURCE_DIR) / "src" / "win")) {
        // The audio hooks run in the library agent, which has no window: they keep their own HRESULT text.
        if (entry.path().parent_path().filename() == "audio") continue;
        if (entry.path().extension() != ".cpp" || home.count(entry.path().filename().string())) continue;
        std::ifstream file(entry.path());
        std::string line;
        while (std::getline(file, line)) {
            if (std::regex_search(line, own)) {
                ampify::test::ReportFailure(entry.path().filename().string().c_str(), 0, "not through the chrome kit: " + line);
            }
        }
    }
}

TEST_CASE(WinCommon_QuotedArgumentsReadBackUnchanged) {
    CHECK(ampify::win::QuoteArgument(L"plain") == L"plain");
    CHECK(ampify::win::QuoteArgument(L"") == L"\"\"");
    const std::wstring arguments[] = {L"two words", L"say \"hi\"", L"C:\\Program Files\\", L"a\\\\\"b", L"", L"tab\there"};
    std::wstring line = L"program.exe";
    for (const std::wstring& argument : arguments) line += L" " + ampify::win::QuoteArgument(argument);

    int count = 0;
    LPWSTR* parsed = CommandLineToArgvW(line.c_str(), &count);
    CHECK(parsed != nullptr && count == 1 + static_cast<int>(std::size(arguments)));
    if (parsed == nullptr) return;
    for (int i = 1; i < count && i <= static_cast<int>(std::size(arguments)); i++) CHECK(parsed[i] == arguments[i - 1]);
    LocalFree(parsed);
}

TEST_CASE(WinCommon_Utf8RoundTrips) {
    const std::string text = "caf\xC3\xA9 \xF0\x9F\x8E\xB5";
    CHECK(ampify::win::FromUtf8(text) == L"caf\u00E9 \U0001F3B5");
    CHECK(ampify::win::ToUtf8(ampify::win::FromUtf8(text)) == text);
    CHECK(ampify::win::ToUtf8(L"").empty());
}

// Windows runs one csrss.exe in each session, session 0 included: only this session's may be listed.
TEST_CASE(WinCommon_ProcessesOfOtherSessionsAreNotListed) {
    DWORD own = 0;
    REQUIRE(ProcessIdToSessionId(GetCurrentProcessId(), &own));
    if (own == 0) return;  // no desktop of its own: every session is listed
    const std::vector<DWORD> ids = ampify::win::ProcessIdsNamed(L"csrss.exe");
    CHECK(!ids.empty());
    for (DWORD id : ids) {
        DWORD session = 0;
        CHECK(ProcessIdToSessionId(id, &session) && session == own);
    }
}

TEST_CASE(WinCommon_ProcessWatchSeesAProgramStartAndEnd) {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    const std::wstring probe = std::wstring(temp) + L"ampify_watch_probe.exe";
    CHECK(CopyFileW(L"C:\\Windows\\System32\\PING.EXE", probe.c_str(), FALSE) != 0);

    ampify::win::ProcessWatch watch(L"ampify_watch_probe.exe");
    ampify::win::ProcessWatch self(L"ampify_tests.exe");
    CHECK(!watch.Running());
    CHECK(self.Running());

    std::wstring line = L"\"" + probe + L"\" -n 30 127.0.0.1";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION started{};
    CHECK(CreateProcessW(probe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                         &startup, &started) != 0);
    CHECK(watch.Running());
    CHECK(watch.Running());

    TerminateProcess(started.hProcess, 0);
    WaitForSingleObject(started.hProcess, 60000);
    CloseHandle(started.hThread);
    CloseHandle(started.hProcess);
    CHECK(!watch.Running());
    DeleteFileW(probe.c_str());
}

namespace {

constexpr wchar_t kTestKey[] = L"Software\\AmpifyTests\\DisplayVersion";

std::wstring ReadDisplayVersion() {
    wchar_t buffer[64]{};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER, kTestKey, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, buffer, &size) !=
        ERROR_SUCCESS) {
        return L"<unreadable>";
    }
    return buffer;
}

}  // namespace

TEST_CASE(WinCommon_AnUpdateChangesTheVersionOfAnExistingUninstallEntryOnly) {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\AmpifyTests");
    // No entry: the copy was not installed by the installer, so no entry is made for it.
    CHECK(!ampify::win::SetDisplayVersion(kTestKey, L"1.1.0"));
    HKEY probe = nullptr;
    CHECK(RegOpenKeyExW(HKEY_CURRENT_USER, kTestKey, 0, KEY_READ, &probe) != ERROR_SUCCESS);
    if (probe) RegCloseKey(probe);

    HKEY key = nullptr;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, kTestKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) == ERROR_SUCCESS);
    const std::wstring before = L"1.0.0";
    RegSetValueExW(key, L"DisplayVersion", 0, REG_SZ, reinterpret_cast<const BYTE*>(before.c_str()),
                   static_cast<DWORD>((before.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    CHECK(ReadDisplayVersion() == L"1.0.0");
    CHECK(ampify::win::SetDisplayVersion(kTestKey, L"1.1.0"));
    CHECK(ReadDisplayVersion() == L"1.1.0");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\AmpifyTests");
}

TEST_CASE(WinCommon_CatalogStorefrontIsTwoLetters) {
    std::wstring storefront = ampify::win::CatalogStorefront();
    CHECK(storefront.size() == 2);
}

// With nothing left in the background, the launcher of an Apple Music session looks for an update when it ends: at
// sign-in alone, a PC only put to sleep never got one.
TEST_CASE(WinBackground_TheEndOfASessionIsWaitedForThenLeftQuiet) {
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::wstring command = L"cmd.exe /c exit";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION session{};
    REQUIRE(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                           &session));
    CHECK(ampify::win::WaitForSessionEnd(session.hProcess, stop, 1));
    SetEvent(stop);  // an installer, an uninstall or `ampify restore` during the quiet minute
    CHECK(!ampify::win::WaitForSessionEnd(session.hProcess, stop, INFINITE));
    CHECK(!ampify::win::WaitForSessionEnd(GetCurrentProcess(), stop, INFINITE));  // and while Apple Music still runs
    CloseHandle(session.hThread);
    CloseHandle(session.hProcess);
    CloseHandle(stop);
}
