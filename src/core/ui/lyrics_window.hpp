#pragma once

// The full-screen player's lyrics around the lines being sung (apple.lyricsBefore, apple.lyricsAfter): how many lines
// show above and below them, and how far the block moves so that it stands centred on them. Most of the time one line
// is sung; in a duet two can be at once, so the sung lines are a span, `first` to `last`, and "before" counts from the
// first one, "after" from the last. kAllLines leaves that side as Apple shows it. Pure arithmetic, for
// src/win/lyrics/lyrics_window.cpp and its tests.

#include <string_view>

namespace ampify {

inline constexpr int kAllLines = -1;
inline constexpr int kMostLines = 5;  // the settings offer 0 to 5, or all

// The lines being sung: none yet (first = last = -1, as before the first line), or first to last.
struct SungLines {
    int first = -1;
    int last = -1;
};

// Whether line `index` shows while `sung` are sung. Before the first line, only the coming ones show.
inline bool LyricLineShown(int index, SungLines sung, int before, int after) {
    if (before != kAllLines && index < sung.first - before) return false;
    if (after != kAllLines && index > sung.last + after) return false;
    return true;
}

// How far to move the lines down (positive) or up while some are hidden, so that the sung one stands in the middle of the
// lyrics area, whose height is `area`: Apple keeps its top at `sungTop`, about a third of the way down, and the few lines
// shown then hung high. `row` is the height of a line of one row. The same for every line, so that only Apple's own
// scroll moves them: centred on each line's height, and between two lines sung at once, they moved twice or more a line.
inline double LyricsCentringShift(double sungTop, double row, double area, int before, int after) {
    if (before == kAllLines || after == kAllLines || area <= 0 || row <= 0) return 0;
    return (area - row) / 2 - sungTop;
}

// The top margin of the lines while some are hidden. Apple scrolls the sung line to the top of its lines and a margin
// of its own puts it lower (412 in an area 1080 high, 1.1792); a quick run of "next" once left that margin at 0, and
// since Ampify moves the scroller as a whole, the lines above the sung one stood outside it. Half the area leaves the
// sung line room above it in the middle. Apple's own margin while a side shows all its lines.
inline double LyricsTopRoom(double appleTop, double area, int before, int after) {
    if (before == kAllLines || after == kAllLines || area <= 0) return appleTop;
    return appleTop > area / 2 ? appleTop : area / 2;
}

inline constexpr double kBrowseSeconds = 2;  // after the last turn of the wheel

// Whether every line still shows once the person has scrolled the lyrics: with only a few lines left, the scroll led to
// an empty page. Apple scrolls back by itself at a coming line, so the others go again once the sung line stands near its
// place, `offPlace` pixels from it, for lines of `row` pixels.
inline bool LyricsStillBrowsed(double secondsSinceScroll, double offPlace, double row) {
    if (secondsSinceScroll < kBrowseSeconds) return true;
    return offPlace > row || offPlace < -row;
}

// A setting's text: "all" (or nothing) for every line, else 0 to kMostLines; anything else counts as all.
inline int LyricLinesOf(std::string_view text) {
    if (text.size() == 1 && text[0] >= '0' && text[0] - '0' <= kMostLines) return text[0] - '0';
    return kAllLines;
}

}  // namespace ampify
