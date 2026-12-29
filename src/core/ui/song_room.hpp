#pragma once
// The right margin Ampify gives the playback bar's song so that it ends short of the toggles (FitSongRoom in
// src/win/ui/ui_service_playbar.cpp), told apart from the margin the layout gives it: Apple's, or a theme's. And the
// room those buttons may take beside a song that stands across the bar from them.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

#include "../ui_render/style.hpp"

namespace ampify {

using uirender::Edges;

// With the song on the left and the buttons on the right, the bar looks even when the buttons weigh about what the
// artwork and the names do, which is less than the display: it keeps an empty end for long titles.
inline constexpr double kButtonsShare = 0.8;
// What counts of a wider display: the artwork, a usual title and its marks. The rest is there for the long titles.
inline constexpr double kBalancedSong = 420;

// What the buttons may still take beside that song, negative when they take too much.
inline double BalancedRoom(double song, double buttons) {
    return std::min(song, kBalancedSong) * kButtonsShare - buttons;
}

inline bool SameEdges(const Edges& a, const Edges& b) {
    constexpr double kTolerance = 0.5;  // layout rounding
    return std::abs(a.left - b.left) < kTolerance && std::abs(a.top - b.top) < kTolerance &&
           std::abs(a.right - b.right) < kTolerance && std::abs(a.bottom - b.bottom) < kTolerance;
}

// A margin Ampify wrote can come back later: the theme engine keeps the value it found when a theme sets the margin,
// and puts it back when that theme goes, sometimes a layout pass after Ampify fitted the song again. So a margin is
// the layout's only when it is none of the last ones Ampify wrote.
class SongMargin {
public:
    // Fitting the song: the layout's margin, to fit from. A margin Ampify did not write is the layout's new one.
    Edges Base(const Edges& current) {
        if (!base_ || !Mine(current)) base_ = current;
        return *base_;
    }

    void Wrote(const Edges& margin) {
        if (written_.size() == kRemembered) written_.erase(written_.begin());
        written_.push_back(margin);
    }

    // Not fitting any more: the layout's margin to put back, only over Ampify's own (a theme's own margin stays).
    std::optional<Edges> Release(const Edges& current) const {
        if (!base_ || !Mine(current)) return std::nullopt;
        return base_;
    }

private:
    // The engine puts back the margin of the fit just before a theme change; a few more cover a resize meanwhile.
    static constexpr std::size_t kRemembered = 8;

    bool Mine(const Edges& current) const {
        return std::any_of(written_.begin(), written_.end(), [&](const Edges& own) { return SameEdges(current, own); });
    }

    std::optional<Edges> base_;
    std::vector<Edges> written_;
};

}  // namespace ampify
