// Windows only: what Ampify.kit.run reads from ampify.exe.
#include <windows.h>

#include <filesystem>
#include <string>
#include <thread>

#include "../../src/win/system/kit_command.hpp"
#include "../test.hpp"

namespace {

std::string SendAndRead(const std::string& sent, bool& complete) {
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, nullptr, 0)) return "no pipe";
    std::thread writer([&sent, write] {
        DWORD written = 0;
        WriteFile(write, sent.data(), static_cast<DWORD>(sent.size()), &written, nullptr);
        CloseHandle(write);
    });
    std::string text = ampify::win::ReadCommandOutput(read, complete);
    writer.join();
    CloseHandle(read);
    return text;
}

}  // namespace

TEST_CASE(KitCommand_ReadsTheMarketplaceOfManyElementsWhole) {
    std::string sent(400 * 1024, 'x');
    sent.back() = '}';
    bool complete = false;
    CHECK(SendAndRead(sent, complete) == sent);
    CHECK(complete);
}

TEST_CASE(KitCommand_ReadsWhatIsWaitingWhileThePipeStaysOpen) {
    HANDLE read = nullptr, write = nullptr;
    CHECK(CreatePipe(&read, &write, nullptr, 64 * 1024) != FALSE);
    CHECK(ampify::win::ReadWaitingOutput(read).empty());
    const std::string sent(20000, 'x');
    DWORD written = 0;
    CHECK(WriteFile(write, sent.data(), static_cast<DWORD>(sent.size()), &written, nullptr) != FALSE);
    CHECK(ampify::win::ReadWaitingOutput(read) == sent);
    CloseHandle(write);
    CloseHandle(read);
}

TEST_CASE(KitCommand_InheritsNoPipeOfAnotherCommand) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    CHECK(CreatePipe(&read, &write, &inherit, 0) != FALSE);
    HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                 OPEN_EXISTING, 0, nullptr);
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    const std::filesystem::path ping = std::filesystem::path(system) / L"PING.EXE";
    HANDLE process = ampify::win::StartCommand(ping, L"ping.exe -n 30 127.0.0.1", nothing, nothing, nothing);
    CHECK(process != nullptr);
    CHECK(WaitForSingleObject(process, 0) == WAIT_TIMEOUT);

    // The pipe has no writer left once this process closes its end, while the other command still runs.
    CloseHandle(write);
    DWORD available = 0;
    CHECK(PeekNamedPipe(read, nullptr, 0, nullptr, &available, nullptr) == FALSE);
    CHECK(GetLastError() == ERROR_BROKEN_PIPE);

    TerminateProcess(process, 0);
    CloseHandle(process);
    CloseHandle(nothing);
    CloseHandle(read);
}

TEST_CASE(KitCommand_TellsAnAnswerCutShort) {
    bool complete = true;
    std::string text = SendAndRead(std::string(ampify::win::kMaxOutputBytes + 1, 'x'), complete);
    CHECK(!complete);
    CHECK(text.size() <= ampify::win::kMaxOutputBytes);
}
