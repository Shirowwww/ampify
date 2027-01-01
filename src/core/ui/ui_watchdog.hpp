#pragma once

// Freeze watch of the interface thread: the logic, without Windows. The heartbeat and the monitor thread are in
// src/win/ui/ui_watchdog.*. A beat is queued to the interface thread about every 200 ms, one at a time; each is stamped
// when queued, and the delay until it runs is the time the thread was blocked. A beat that waits 300 ms or more is a
// stall, logged once it runs, with what the interface was doing when the wait was noticed (ActivityScope). Most of them
// are Apple Music's or Windows' own work: the thread's stack, read meanwhile, says whose.

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ampify {

inline constexpr int64_t kStallMs = 300;
inline constexpr int64_t kSummaryMs = 60000;
inline constexpr int64_t kSlowBeatMs = 100;  // a minute whose worst wait stays below this writes no summary

// What the interface thread is doing now, or nullptr. Read from the monitor thread; only the interface thread sets it.
const char* CurrentActivity();

// Names the work of the interface thread for the stall line. Nests: the inner name shows until it ends.
class ActivityScope {
public:
    explicit ActivityScope(const char* name);
    ~ActivityScope();
    ActivityScope(const ActivityScope&) = delete;
    ActivityScope& operator=(const ActivityScope&) = delete;

private:
    const char* m_previous;
};

// Keeps the monitor from queuing a beat while an earlier one still waits: a blocked interface thread must not pile up
// closures. Any thread.
class BeatGate {
public:
    // True when the caller may queue a beat now; false while one is waiting.
    bool TryTake();

    // The waiting beat ran, or its post was refused.
    void Release();

private:
    std::atomic<bool> m_pending{false};
};

class UiStallMonitor {
public:
    explicit UiStallMonitor(int64_t startMs);

    // Monitor thread: a beat is queued at `nowMs`. Call it before queuing, one beat at a time (BeatGate).
    void Posted(int64_t nowMs);

    // Interface thread: the queued beat runs at `nowMs`.
    void Ran(int64_t nowMs);

    // Any thread: how long the queued beat has waited at `nowMs`, 0 when none waits.
    int64_t WaitingMs(int64_t nowMs) const;

    // Called by the monitor thread every 100 ms or so. Returns the lines to log now.
    std::vector<std::string> Check(int64_t nowMs, const char* activity);

private:
    static constexpr int64_t kNone = -1;
    std::atomic<int64_t> m_postedAt{kNone};   // the beat waiting to run, kNone when none waits
    std::atomic<int64_t> m_lastDelay{kNone};  // of the last beat that ran, until Check reads it
    std::atomic<int64_t> m_beats{0};
    std::atomic<int64_t> m_worstDelay{0};

    // Monitor thread only.
    int64_t m_windowStart;
    bool m_inStall = false;
    std::string m_stallActivity;
    int m_stallsInWindow = 0;
};

std::string StallLine(int64_t ms, const std::string& activity);

// When to read the interface thread's stack: as a stall is noticed, then twice more while it lasts. A few stalls tell
// enough, so a run stops at kMostStacks.
inline constexpr int kMostStacks = 60;
class StackMoments {
public:
    // Monitor thread, at each check: `waitingMs` is UiStallMonitor::WaitingMs, 0 once the interface answers.
    bool Due(int64_t waitingMs);

private:
    int m_taken = 0;
    int m_inStall = 0;
};

// One frame of a stack: a place in a module, which a symbol file turns into a function.
struct StackPlace {
    std::string module;
    uint64_t offset = 0;
    bool operator==(const StackPlace&) const = default;
};

// The log's line, innermost frame first, a module named once for the frames that follow each other in it and a frame
// that repeats itself (a layout pass goes down the tree that way) written once.
inline constexpr char kStackLineStart[] = "UI thread stack after ";
std::string StackLine(int64_t waitingMs, const std::vector<StackPlace>& places);

}  // namespace ampify
