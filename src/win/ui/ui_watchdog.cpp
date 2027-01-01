#include "ui_watchdog.hpp"

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "../../core/player/presence.hpp"
#include "../../core/ui/ui_watchdog.hpp"
#include "../system/thread_stack.hpp"
#include "../xaml/ui_thread.hpp"

namespace ampify::win {

namespace {

constexpr auto kMonitorStep = std::chrono::milliseconds(100);
// While nobody sees the window, a freeze matters less than waking the interface thread five times a second: the
// steps space out, a beat each second.
constexpr auto kUnseenMonitorStep = std::chrono::milliseconds(500);
constexpr int kBeatEveryMonitorSteps = 2;  // 200 ms

// The running watch, for InterfaceStalledMs; null before it starts and once it stopped.
std::mutex g_watchLock;
std::shared_ptr<UiStallMonitor> g_watch;

void Publish(std::shared_ptr<UiStallMonitor> monitor) {
    std::lock_guard<std::mutex> guard(g_watchLock);
    g_watch = std::move(monitor);
}

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Read on the interface thread, once.
struct WatchedThread {
    std::mutex lock;
    std::shared_ptr<ThreadStack> stack;
};

void WriteStack(WatchedThread& thread, int64_t waitingMs, Journal& journal) {
    std::shared_ptr<ThreadStack> stack;
    {
        std::lock_guard<std::mutex> guard(thread.lock);
        stack = thread.stack;
    }
    if (!stack) return;
    const std::vector<StackPlace> places = stack->Read();
    if (!places.empty()) journal.Write(StackLine(waitingMs, places));
}

void Watch(Journal& journal) {
    while (!UiThreadAttached()) std::this_thread::sleep_for(kMonitorStep);
    auto thread = std::make_shared<WatchedThread>();
    PostToUiThread([thread] {
        std::shared_ptr<ThreadStack> stack = ThreadStack::OfThisThread();
        std::lock_guard<std::mutex> guard(thread->lock);
        thread->stack = std::move(stack);
    });
    StackMoments moments;

    auto monitor = std::make_shared<UiStallMonitor>(NowMs());
    auto gate = std::make_shared<BeatGate>();
    Publish(monitor);
    journal.Write("UI watchdog on: a freeze of 300 ms or more is logged with what Ampify was doing, a summary each minute that was slow");
    for (int step = 0;; ++step) {
        // A beat is queued only when the last one ran: a frozen interface thread must not pile up closures.
        if (step % kBeatEveryMonitorSteps == 0 && gate->TryTake()) {
            // Stamped when queued: the wait until it runs is the block. The copies keep the monitor alive for late beats.
            monitor->Posted(NowMs());
            bool queued = PostToUiThread([monitor, gate] {
                monitor->Ran(NowMs());
                gate->Release();
            });
            if (!queued) {
                gate->Release();
                Publish(nullptr);
                journal.Write("UI watchdog off: the interface thread no longer takes work");
                return;
            }
        }
        if (const int64_t waiting = monitor->WaitingMs(NowMs()); moments.Due(waiting)) WriteStack(*thread, waiting, journal);
        for (const std::string& line : monitor->Check(NowMs(), CurrentActivity())) journal.Write(line);
        std::this_thread::sleep_for(InterfacePresence().Seen() ? kMonitorStep : kUnseenMonitorStep);
    }
}

}  // namespace

int64_t InterfaceStalledMs() {
    std::shared_ptr<UiStallMonitor> monitor;
    {
        std::lock_guard<std::mutex> guard(g_watchLock);
        monitor = g_watch;
    }
    return monitor ? monitor->WaitingMs(NowMs()) : 0;
}

void StartUiWatchdog(Journal& journal) {
    // Detached on purpose: the watch ends with the process, like the kernel's other threads.
    std::thread([&journal] { Watch(journal); }).detach();
}

}  // namespace ampify::win
