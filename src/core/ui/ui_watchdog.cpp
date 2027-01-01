#include "ui_watchdog.hpp"

#include <array>
#include <charconv>

namespace ampify {

namespace {

std::atomic<const char*> g_activity{nullptr};

}  // namespace

const char* CurrentActivity() {
    return g_activity.load(std::memory_order_acquire);
}

ActivityScope::ActivityScope(const char* name) : m_previous(g_activity.exchange(name, std::memory_order_acq_rel)) {}

ActivityScope::~ActivityScope() {
    g_activity.store(m_previous, std::memory_order_release);
}

bool BeatGate::TryTake() {
    return !m_pending.exchange(true, std::memory_order_acq_rel);
}

void BeatGate::Release() {
    m_pending.store(false, std::memory_order_release);
}

UiStallMonitor::UiStallMonitor(int64_t startMs) : m_windowStart(startMs) {}

void UiStallMonitor::Posted(int64_t nowMs) {
    m_postedAt.store(nowMs, std::memory_order_release);
}

void UiStallMonitor::Ran(int64_t nowMs) {
    int64_t posted = m_postedAt.exchange(kNone, std::memory_order_acq_rel);
    if (posted == kNone) return;
    int64_t delay = nowMs - posted;
    int64_t worst = m_worstDelay.load(std::memory_order_relaxed);
    while (delay > worst && !m_worstDelay.compare_exchange_weak(worst, delay, std::memory_order_relaxed)) {
    }
    m_beats.fetch_add(1, std::memory_order_relaxed);
    m_lastDelay.store(delay, std::memory_order_release);
}

int64_t UiStallMonitor::WaitingMs(int64_t nowMs) const {
    int64_t posted = m_postedAt.load(std::memory_order_acquire);
    return posted == kNone || nowMs < posted ? 0 : nowMs - posted;
}

std::vector<std::string> UiStallMonitor::Check(int64_t nowMs, const char* activity) {
    std::vector<std::string> lines;
    const std::string now = activity ? activity : "";
    int64_t delay = m_lastDelay.exchange(kNone, std::memory_order_acq_rel);
    if (delay != kNone) {
        if (delay >= kStallMs) {
            lines.push_back(StallLine(delay, m_inStall ? m_stallActivity : now));
            m_stallsInWindow++;
        }
        m_inStall = false;
    }
    if (!m_inStall && WaitingMs(nowMs) >= kStallMs) {
        m_inStall = true;
        m_stallActivity = now;
    }
    if (nowMs - m_windowStart >= kSummaryMs) {
        const int64_t beats = m_beats.exchange(0);
        const int64_t worst = m_worstDelay.exchange(0);
        // A minute the interface answered at once says nothing: a line each minute filled the log for hours.
        if (m_stallsInWindow > 0 || worst >= kSlowBeatMs) {
            lines.push_back("UI watchdog, last minute: " + std::to_string(beats) + " beats, worst delay " +
                            std::to_string(worst) + " ms, " + std::to_string(m_stallsInWindow) + " stall(s)");
        }
        m_stallsInWindow = 0;
        m_windowStart = nowMs;
    }
    return lines;
}

std::string StallLine(int64_t ms, const std::string& activity) {
    return "UI thread stalled " + std::to_string(ms) + " ms, while: " + (activity.empty() ? "no Ampify work" : activity);
}

bool StackMoments::Due(int64_t waitingMs) {
    constexpr std::array<int64_t, 3> kAfter{kStallMs, 1000, 2500};
    if (waitingMs < kStallMs) {
        m_inStall = 0;
        return false;
    }
    if (m_taken == kMostStacks || m_inStall == static_cast<int>(kAfter.size()) || waitingMs < kAfter[m_inStall]) return false;
    m_inStall++;
    m_taken++;
    return true;
}

std::string StackLine(int64_t waitingMs, const std::vector<StackPlace>& places) {
    std::string line = kStackLineStart + std::to_string(waitingMs) + " ms:";
    for (std::size_t at = 0; at < places.size();) {
        const StackPlace& place = places[at];
        if (at == 0 || places[at - 1].module != place.module) line += (at == 0 ? " " : " < ") + place.module;
        std::array<char, 17> digits{};
        const auto end = std::to_chars(digits.data(), digits.data() + digits.size(), place.offset, 16).ptr;
        line += " " + std::string(digits.data(), end);
        std::size_t times = 1;
        while (at + times < places.size() && places[at + times] == place) times++;
        if (times > 1) line += " (" + std::to_string(times) + " times)";
        at += times;
    }
    return line;
}

}  // namespace ampify
