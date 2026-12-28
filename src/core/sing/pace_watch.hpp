#pragma once

// Whether Sing's studio mode keeps up on this computer: the time of each model window against the model's budget
// (ModelSpec::RunBudget). A window over budget now and then is a busy moment, and StudioStream covers it with the
// song as it is. Most of the last windows over it is a graphics card too slow for the model: the voice then comes
// back for a moment every hop, which is no karaoke, and Sing goes to light mode instead. Their average is what the
// diagnostic shows. Pure C++.

#include <array>
#include <cmath>
#include <cstddef>

namespace ampify::sing {

class PaceWatch {
public:
    static constexpr size_t kWindows = 8;  // the last windows judged
    static constexpr size_t kSlowest = 5;  // over budget among them: too slow

    explicit PaceWatch(double budgetSeconds) : m_budget(budgetSeconds) {}

    void Add(double seconds) {
        m_seconds[m_next] = seconds;
        m_next = (m_next + 1) % kWindows;
        if (m_seen < kWindows) m_seen++;
    }

    bool TooSlow() const {
        size_t over = 0;
        for (size_t i = 0; i < m_seen; i++) over += m_seconds[i] <= m_budget ? 0 : 1;  // NaN: no proof of speed
        return m_seen == kWindows && over >= kSlowest;
    }

    // The last windows' average time, 0 before the first one; a time that is not a number is left out.
    double Average() const {
        double sum = 0;
        size_t count = 0;
        for (size_t i = 0; i < m_seen; i++) {
            if (!std::isfinite(m_seconds[i])) continue;
            sum += m_seconds[i];
            count++;
        }
        return count == 0 ? 0 : sum / static_cast<double>(count);
    }

    void Clear() {
        m_seen = 0;
        m_next = 0;
    }

    double Budget() const { return m_budget; }

private:
    double m_budget;
    std::array<double, kWindows> m_seconds{};
    size_t m_next = 0;
    size_t m_seen = 0;
};

// Whether the loaded model still runs at all: a graphics card that went away (a driver updated or restarted, a laptop's
// card put to sleep) fails every window from then on, and only a model loaded again runs on it.
class FailureWatch {
public:
    static constexpr int kInARow = 3;  // windows that fail one after the other: no passing trouble
    enum class Verdict { Runs, LoadAgain, GiveUp };

    // One window ran, or not. A model that fails from its first window on would only fail again once reloaded.
    Verdict Add(bool ran) {
        if (ran) {
            m_failed = 0;
            m_everRan = true;
            return Verdict::Runs;
        }
        if (++m_failed < kInARow) return Verdict::Runs;
        m_failed = 0;
        return m_everRan ? Verdict::LoadAgain : Verdict::GiveUp;
    }

private:
    int m_failed = 0;
    bool m_everRan = false;
};

}  // namespace ampify::sing
