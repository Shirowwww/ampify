#pragma once

// Reads the stack of one of this process's threads from another one, for the freeze log: where the interface thread is
// while it does not answer. The thread is stopped only for the copy of its stack, some microseconds; the copy is walked
// once it runs again, so a lock it holds cannot block the reader. Nothing is hooked or written in the thread.

#include <cstdint>
#include <memory>
#include <vector>

#include "../../core/ui/ui_watchdog.hpp"

namespace ampify::win {

class ThreadStack {
public:
    // To call on the thread to read. Null when Windows refuses a handle on it.
    static std::shared_ptr<ThreadStack> OfThisThread();
    ~ThreadStack();
    ThreadStack(const ThreadStack&) = delete;
    ThreadStack& operator=(const ThreadStack&) = delete;

    // On another thread, one at a time: the frames, innermost first. Empty when the stack cannot be read.
    std::vector<StackPlace> Read();

private:
    ThreadStack(void* thread, std::uint64_t low, std::uint64_t high);

    void* m_thread;
    std::uint64_t m_low, m_high;          // the stack's bounds
    std::vector<std::uint64_t> m_copy;  // made once: nothing is allocated while the thread is stopped
};

}  // namespace ampify::win
