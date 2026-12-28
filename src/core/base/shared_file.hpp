#pragma once

// What it takes for several processes to share one small file. At a start of Apple Music the launcher, the kernel in
// both of Apple's processes and the command line all read and write state.txt and settings.txt within a few seconds.

#include <filesystem>
#include <fstream>

namespace ampify {

// A name beside `file` for its next content, of this write alone: with one name for all, two writers filled the same
// temporary file and half of one's content was moved into place by the other.
std::filesystem::path TemporaryBeside(const std::filesystem::path& file);

// Removes the temporary files of `file` (TemporaryBeside) that a process ended without moving into place, once they
// are ten minutes old: each name is new, so nothing else would ever replace them.
void RemoveLeftovers(const std::filesystem::path& file);

// Waits until what was written to `file` is on the disk. A drive that cannot say (some network shares) is not waited for.
void FlushToDisk(const std::filesystem::path& file);

// Moves `temporary` over `target` in one step. A reader that holds it open makes Windows refuse: tried again for a fifth
// of a second. False, with both files left as they are, after that. Windows' step is not always instant: once in some
// thousands, the target cannot be found for 6 to 52 ms. Read it with OpenShared, and ask IsMissing whether it exists.
bool MoveOver(const std::filesystem::path& temporary, const std::filesystem::path& target);

// Whether `file` does not exist. One that is being replaced (MoveOver) or that the system refuses to show exists.
bool IsMissing(const std::filesystem::path& file);

// `file` opened for reading, in binary, after a short wait when it is being replaced or held by another program.
std::ifstream OpenShared(const std::filesystem::path& file);

// One process at a time between the reading of `file` and its writing, for as long as this lives. Not Taken when
// another process kept its turn for two seconds. Where the system gives no lock, the turn is taken without one.
class FileTurn {
public:
    explicit FileTurn(const std::filesystem::path& file);
    ~FileTurn();
    FileTurn(const FileTurn&) = delete;
    FileTurn& operator=(const FileTurn&) = delete;

    bool Taken() const { return m_taken; }

private:
#ifdef _WIN32
    void* m_mutex = nullptr;
    bool m_owned = false;  // the mutex is ours to release
#else
    int m_folder = -1;
#endif
    bool m_taken = true;
};

}  // namespace ampify
