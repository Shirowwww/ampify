#pragma once

// The width an element shows while `transition: width` eases it towards the one Apple Music wrote
// (src/win/theme/width_glide.cpp writes it): over the time that write took to come, linearly, as a progress line moves.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>

namespace ampify::theme {

class WidthEase {
public:
    using Time = std::chrono::steady_clock::time_point;

    // A write that moves back, or forward by more than this share of the parent's width, is a seek or a new song: the
    // width jumps there, as Apple shows it.
    static constexpr double kJumpShare = 0.08;

    // Apple wrote `width` in a parent `room` wide; it is reached in `capMs` at most. The width to show now, or nullopt
    // when there is nothing to write.
    std::optional<double> Written(double width, double room, double capMs, Time now) {
        if (!std::isfinite(width) || width < 0) {  // Auto: nothing to glide from or to, and Apple's width to keep
            m_known = m_moving = false;
            return std::nullopt;
        }
        const double since = std::chrono::duration<double, std::milli>(now - m_lastWrite).count();
        m_lastWrite = now;
        m_target = width;
        const bool jump = !m_known || width < m_shown || width - m_shown > room * kJumpShare;
        m_known = true;
        m_moving = !jump;
        if (jump) return m_shown = width;
        m_from = m_shown;
        m_durationMs = std::clamp(since, 1.0, std::max(capMs, 1.0));
        m_start = now;
        return m_from;
    }

    // The width of the frame drawn at `now`, or nullopt when it moved less than `step` since the last one.
    std::optional<double> Frame(Time now, double step) {
        if (!m_moving) return std::nullopt;
        const double t = std::chrono::duration<double, std::milli>(now - m_start).count() / m_durationMs;
        if (t >= 1) return End();
        const double width = m_from + (m_target - m_from) * t;
        if (std::abs(width - m_shown) < step) return std::nullopt;
        return m_shown = width;
    }

    // Stops where Apple put the element. Nullopt when it was not moving.
    std::optional<double> End() {
        if (!m_moving) return std::nullopt;
        m_moving = false;
        return m_shown = m_target;
    }

    bool Moving() const { return m_moving; }

    // The last width Apple wrote, to give back.
    std::optional<double> Apple() const { return m_known ? std::optional<double>(m_target) : std::nullopt; }

private:
    double m_target = 0;      // the last width Apple wrote
    double m_from = 0;        // where the glide started
    double m_shown = 0;       // what the element shows
    double m_durationMs = 0;  // of the glide on its way
    Time m_start{};
    Time m_lastWrite{};
    bool m_known = false;  // a first width was seen
    bool m_moving = false;
};

}  // namespace ampify::theme
