#include "shared_file.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "text_util.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cwctype>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ampify {

namespace {

constexpr int kMoveTries = 40;
constexpr std::chrono::milliseconds kMovePause{5};
constexpr std::chrono::milliseconds kTurnWait{2000};
// A write takes milliseconds: a temporary file this old was left by a process that ended before moving it.
constexpr std::chrono::minutes kLeftoverAge{10};

#ifdef _WIN32

unsigned long ProcessNumber() { return GetCurrentProcessId(); }

// FILE_RENAME_INFO with the flags of FileRenameInfoEx, which older SDK headers lack.
struct RenameInfo {
    DWORD flags;
    HANDLE root;
    DWORD nameBytes;
    WCHAR name[1];
};

// The POSIX rename: it replaces a target that another program holds open with delete sharing (an editor, an antivirus),
// where MoveFileEx refuses and used to be helped by removing the target first.
bool MoveInOneStep(const std::filesystem::path& temporary, const std::filesystem::path& target) {
    constexpr auto kRenameInfoEx = static_cast<FILE_INFO_BY_HANDLE_CLASS>(22);
    constexpr DWORD kReplaceExisting = 0x1;
    constexpr DWORD kPosixSemantics = 0x2;
    const std::wstring name = std::filesystem::absolute(target).native();
    const size_t nameBytes = name.size() * sizeof(wchar_t);
    std::vector<std::byte> buffer(sizeof(RenameInfo) + nameBytes);
    auto* info = reinterpret_cast<RenameInfo*>(buffer.data());
    info->flags = kReplaceExisting | kPosixSemantics;
    info->nameBytes = static_cast<DWORD>(nameBytes);
    std::memcpy(info->name, name.data(), nameBytes);

    HANDLE file = CreateFileW(temporary.c_str(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const bool moved = SetFileInformationByHandle(file, kRenameInfoEx, buffer.data(), static_cast<DWORD>(buffer.size())) != 0;
    const DWORD refusal = moved ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    // Only a disk without that rename (FAT, some network shares) gets the other one: with MoveFileEx the target is
    // missing for a moment, which a reader hit once in about a thousand readings.
    const bool unknown = refusal == ERROR_INVALID_PARAMETER || refusal == ERROR_NOT_SUPPORTED || refusal == ERROR_INVALID_FUNCTION;
    if (!unknown) return moved;
    return MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

// One name per file, however its path is written. Only the folder is resolved: asked for the file itself while another
// process replaces it, Windows answers with the place of the deleted one, and two processes took turns on two names.
std::wstring TurnName(const std::filesystem::path& file) {
    std::error_code ec;
    const std::filesystem::path absolute = std::filesystem::absolute(file, ec);
    std::filesystem::path folder = std::filesystem::weakly_canonical(absolute.parent_path(), ec);
    if (ec) folder = absolute.parent_path();
    const std::filesystem::path whole = folder / absolute.filename();
    uint64_t hash = 14695981039346656037ull;  // FNV-1a
    for (wchar_t c : whole.native()) hash = (hash ^ static_cast<uint64_t>(std::towlower(c))) * 1099511628211ull;
    return L"Local\\Ampify.file." + std::to_wstring(hash);
}

#else

unsigned long ProcessNumber() { return static_cast<unsigned long>(getpid()); }

bool MoveInOneStep(const std::filesystem::path& temporary, const std::filesystem::path& target) {
    std::error_code ec;
    std::filesystem::rename(temporary, target, ec);
    return !ec;
}

#endif

}  // namespace

std::filesystem::path TemporaryBeside(const std::filesystem::path& file) {
    static std::atomic<unsigned> count{0};
    std::filesystem::path temporary = file;
    temporary += "." + std::to_string(ProcessNumber()) + "-" + std::to_string(++count) + ".tmp";
    return temporary;
}

void RemoveLeftovers(const std::filesystem::path& file) {
    const std::string prefix = PathToUtf8(file.filename()) + ".";
    std::error_code ec;
    const auto oldest = std::filesystem::file_time_type::clock::now() - kLeftoverAge;
    for (const auto& entry : std::filesystem::directory_iterator(file.parent_path().empty() ? "." : file.parent_path(), ec)) {
        const std::string name = PathToUtf8(entry.path().filename());
        std::error_code ignored;
        if (name.size() <= prefix.size() + 4 || name.compare(0, prefix.size(), prefix) != 0 ||
            entry.path().extension() != ".tmp" || entry.last_write_time(ignored) > oldest || ignored) {
            continue;
        }
        std::filesystem::remove(entry.path(), ignored);
    }
}

bool MoveOver(const std::filesystem::path& temporary, const std::filesystem::path& target) {
    for (int tries = 1; !MoveInOneStep(temporary, target); tries++) {
        std::error_code ignored;
        if (tries == kMoveTries || !std::filesystem::is_regular_file(target, ignored)) return false;
        std::this_thread::sleep_for(kMovePause);
    }
    return true;
}

#ifdef _WIN32

FileTurn::FileTurn(const std::filesystem::path& file) : m_mutex(CreateMutexW(nullptr, FALSE, TurnName(file).c_str())) {
    if (!m_mutex) return;
    // Abandoned: its owner ended in the middle of a turn. The file is whole, since it is only ever replaced. A wait
    // that fails takes the turn without the lock, as where the system gives none.
    const DWORD waited = WaitForSingleObject(m_mutex, static_cast<DWORD>(kTurnWait.count()));
    m_owned = waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED;
    m_taken = waited != WAIT_TIMEOUT;
}

FileTurn::~FileTurn() {
    if (!m_mutex) return;
    if (m_owned) ReleaseMutex(m_mutex);
    CloseHandle(m_mutex);
}

#else

// The lock is on the folder: a lock file would be one more file in the kit, and the file itself is replaced.
FileTurn::FileTurn(const std::filesystem::path& file) {
    const std::filesystem::path folder = file.has_parent_path() ? file.parent_path() : std::filesystem::path(".");
    m_folder = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (m_folder < 0) return;
    const auto until = std::chrono::steady_clock::now() + kTurnWait;
    while (flock(m_folder, LOCK_EX | LOCK_NB) != 0) {
        if (errno != EWOULDBLOCK && errno != EINTR) return;  // a disk without locks: the turn is taken without one
        if (std::chrono::steady_clock::now() >= until) {
            m_taken = false;
            return;
        }
        std::this_thread::sleep_for(kMovePause);
    }
}

FileTurn::~FileTurn() {
    if (m_folder >= 0) close(m_folder);
}

#endif

}  // namespace ampify
