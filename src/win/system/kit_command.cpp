#include "kit_command.hpp"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <thread>

#include "release_facts.hpp"
#include "win_common.hpp"

namespace ampify::win {

namespace {

// How long a command may take to end once it has closed its output. The work itself has no limit here: installing Sing
// downloads for many minutes, and curl gives up on a dead connection (src/cli/platform.cpp).
constexpr DWORD kExitLimitMs = 5 * 60 * 1000;

struct RunResult {
    int code = -1;
    std::string out;
    std::string err;
};

RunResult RunAmpify(const std::vector<std::string>& arguments) {
    RunResult result;
    std::filesystem::path program = KernelFolder() / kCliFile;
    if (!std::filesystem::exists(program)) {
        result.err = std::string(kCliFile) + " not found next to the kernel: " + ToUtf8(program.wstring());
        return result;
    }
    std::wstring commandLine = QuoteArgument(program.wstring());
    for (const std::string& argument : arguments) commandLine += L" " + QuoteArgument(FromUtf8(argument));

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE outRead = nullptr, outWrite = nullptr, errRead = nullptr, errWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &inherit, 0) || !CreatePipe(&errRead, &errWrite, &inherit, 0)) {
        result.err = "could not create the pipe";
        return result;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

    HANDLE process = StartCommand(program, commandLine, input, outWrite, errWrite);
    const DWORD failure = process ? ERROR_SUCCESS : GetLastError();
    CloseHandle(outWrite);
    CloseHandle(errWrite);
    if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
    if (!process) {
        CloseHandle(outRead);
        CloseHandle(errRead);
        result.err = std::string(kCliFile) + " did not start (error " + std::to_string(failure) + ")";
        return result;
    }

    std::string errText;
    bool errComplete = true, outComplete = true;
    std::thread errReader([&errText, &errComplete, errRead] { errText = ReadCommandOutput(errRead, errComplete); });
    result.out = ReadCommandOutput(outRead, outComplete);
    if (WaitForSingleObject(process, kExitLimitMs) == WAIT_TIMEOUT) {
        TerminateProcess(process, 1);
        WaitForSingleObject(process, 5000);
    } else {
        DWORD code = 1;
        GetExitCodeProcess(process, &code);
        result.code = static_cast<int>(code);
    }
    errReader.join();
    result.err = std::move(errText);
    if (!outComplete) result.err += "\nthe answer of " + std::string(kCliFile) + " is too long and was cut";
    CloseHandle(outRead);
    CloseHandle(errRead);
    CloseHandle(process);
    return result;
}

}  // namespace

std::filesystem::path KernelFolder() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&KernelFolder), &module);
    wchar_t path[MAX_PATH * 2] = {};
    DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return std::filesystem::path(std::wstring(path, length)).parent_path();
}

void* StartCommand(const std::filesystem::path& program, std::wstring commandLine, void* input, void* output,
                   void* error) {
    std::vector<HANDLE> handles;
    for (HANDLE handle : {input, output, error}) {
        const bool usable = handle != nullptr && handle != INVALID_HANDLE_VALUE;
        if (usable && std::find(handles.begin(), handles.end(), handle) == handles.end()) handles.push_back(handle);
    }
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);  // asks for the size only
    std::vector<std::byte> storage(size);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size)) return nullptr;

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input;
    startup.StartupInfo.hStdOutput = output;
    startup.StartupInfo.hStdError = error;
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION process{};
    const bool started =
        UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(),
                                  handles.size() * sizeof(HANDLE), nullptr, nullptr) &&
        CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                       CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, program.parent_path().c_str(),
                       &startup.StartupInfo, &process);
    const DWORD failure = started ? ERROR_SUCCESS : GetLastError();
    DeleteProcThreadAttributeList(attributes);
    if (!started) {
        SetLastError(failure);
        return nullptr;
    }
    CloseHandle(process.hThread);
    return process.hProcess;
}

std::string ReadCommandOutput(void* pipe, bool& complete) {
    std::string text;
    complete = true;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        if (text.size() + read > kMaxOutputBytes) complete = false;
        if (complete) text.append(buffer, read);
    }
    return text;
}

std::string ReadWaitingOutput(void* pipe) {
    std::string text;
    DWORD waiting = 0;
    while (text.size() < kMaxOutputBytes && PeekNamedPipe(pipe, nullptr, 0, nullptr, &waiting, nullptr) && waiting > 0) {
        const std::size_t had = text.size();
        text.resize(had + waiting);
        DWORD read = 0;
        const bool ok = ReadFile(pipe, text.data() + had, waiting, &read, nullptr) != FALSE;
        text.resize(had + (ok ? read : 0));
        if (!ok) break;
    }
    return text;
}

void RunAmpifyInBackground(const std::vector<std::string>& arguments, std::function<void(int code)> done) {
    RunAmpifyForOutput(arguments, [done = std::move(done)](int code, const std::string&) { done(code); });
}

void RunAmpifyForOutput(const std::vector<std::string>& arguments,
                        std::function<void(int code, const std::string& text)> done) {
    std::thread([arguments, done = std::move(done)] {
        RunResult result;
        try {
            result = RunAmpify(arguments);
        } catch (...) {
            // A command that cannot start leaves the code at -1.
        }
        try {
            done(result.code, result.code == 0 ? result.out : result.err);
        } catch (...) {
            // The callback threw: nothing may escape a detached thread.
        }
    }).detach();
}

KitCommandRunner::KitCommandRunner(Journal& journal) : m_journal(journal) {}

void KitCommandRunner::RunKitCommand(const std::string& owner, const std::vector<std::string>& arguments, Done done) {
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> guard(m_owners->lock);
        generation = m_owners->generation[owner];
    }
    std::shared_ptr<Owners> owners = m_owners;
    Journal* journal = &m_journal;
    // Detached: a run outlives nothing but itself, and Forget stops its report from reaching a stopped element.
    std::thread([owners, owner, generation, arguments, done = std::move(done), journal] {
        RunResult result;
        try {
            result = RunAmpify(arguments);
        } catch (...) {
            result.err = "exception while running ampify";
        }
        journal->Write("Ampify: ampify " + arguments.front() + " finished (code " + std::to_string(result.code) + ")");
        std::lock_guard<std::mutex> guard(owners->lock);
        if (owners->generation[owner] != generation) return;
        try {
            done(result.code, result.out, result.err);
        } catch (...) {
            // The callback threw: nothing may escape a detached thread.
        }
    }).detach();
}

void KitCommandRunner::Forget(const std::string& owner) {
    std::lock_guard<std::mutex> guard(m_owners->lock);
    m_owners->generation[owner]++;
}

}  // namespace ampify::win
