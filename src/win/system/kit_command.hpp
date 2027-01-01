#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../core/base/journal.hpp"
#include "../../core/natives/kit.hpp"

namespace ampify::win {

// The most a command may answer. `market --json` grows with the catalog and with what is installed: 376 KB with 38
// elements.
inline constexpr std::size_t kMaxOutputBytes = std::size_t{8} << 20;

// The folder of the program or DLL this code is in: for the kernel, where Ampify puts ampify.exe.
std::filesystem::path KernelFolder();

// Reads a command's pipe (a HANDLE) to the end whatever the size, so the command never blocks on a full pipe.
// `complete` is false when the text was cut at kMaxOutputBytes.
std::string ReadCommandOutput(void* pipe, bool& complete);

// What a program that has ended left in `pipe`, without waiting for more: a program it started may hold the pipe open.
std::string ReadWaitingOutput(void* pipe);

// Starts a program with no window and these standard handles (HANDLEs), the only ones it inherits: the Marketplace runs
// several commands at once, and one that also held another's pipe kept that one from ending. Returns the process, which
// the caller closes, or null with the reason in GetLastError.
void* StartCommand(const std::filesystem::path& program, std::wstring commandLine, void* input, void* output,
                   void* error);

// Runs ampify.exe with these arguments on a thread of its own, with no window, and calls `done` there with its exit code.
void RunAmpifyInBackground(const std::vector<std::string>& arguments, std::function<void(int code)> done);
// The same, with what the command wrote: its output, or its errors when it failed.
void RunAmpifyForOutput(const std::vector<std::string>& arguments,
                        std::function<void(int code, const std::string& text)> done);

// Ampify.kit.run on Windows: runs ampify.exe, which sits beside ampify_kernel.dll, with no window and no input (a question
// gets end of file, so only --yes acts), and reports its exit code and output.
class KitCommandRunner final : public KitCommandHost {
public:
    explicit KitCommandRunner(Journal& journal);

    void RunKitCommand(const std::string& owner, const std::vector<std::string>& arguments, Done done) override;
    void Forget(const std::string& owner) override;

private:
    // Shared with the threads of the runs: each run reports only if its owner's generation did not change.
    struct Owners {
        std::mutex lock;
        std::map<std::string, std::uint64_t> generation;
    };

    std::shared_ptr<Owners> m_owners = std::make_shared<Owners>();
    Journal& m_journal;
};

}  // namespace ampify::win
