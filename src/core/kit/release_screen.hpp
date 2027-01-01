#pragma once

// What the panel shown after an update puts forward: up to eight things of the releases that came, each with a
// short text, a picture drawn from a few values, and a way to it. facts/whats_new.json holds them in every language and
// tools/whats_new.py checks it. The full list of changes stays the release's section of CHANGELOG.md. Portable.

#include <string>
#include <string_view>
#include <vector>

namespace ampify {

// The picture beside a highlight, over the moving cover of the release.
struct ReleaseScene {
    enum class Kind {
        Cover,   // the release's number alone
        Number,  // counts from one value to another
        Tiles,   // scattered squares fall into order
        Card,    // a song's card with a button
        Icon,    // one symbol of Segoe Fluent Icons
        Looks,   // a small Apple Music that goes from one look to the next
        Bars,    // a chart that grows
        Lyrics,  // lines of text, lit one after the other
        Window,  // a small dialog that takes one cover's colours, then the next one's
    };
    Kind kind = Kind::Cover;
    double from = 0, to = 0;
    std::string unit;            // after the number, its space included
    std::string title, detail, button;  // of the card
    char32_t glyph = 0;
};

enum class ReleaseTarget { None, Marketplace, Settings };

struct ReleaseHighlight {
    std::string title;
    std::string text;
    ReleaseScene scene;
    ReleaseTarget opens = ReleaseTarget::None;
};

struct ReleaseScreen {
    std::string version;
    std::vector<ReleaseHighlight> highlights;
};

inline constexpr std::size_t kMostHighlights = 8;

// What to show a person who ran `previous` before `current`, in `language`, English where that one is missing: the
// highlights of `current`, then those of the releases they skipped. None of them leaves the release's number, beside the
// list of its changes.
ReleaseScreen ReadReleaseScreen(std::string_view json, std::string_view language, std::string_view previous,
                                std::string_view current);

// The first release of the file, the newest; empty for a text that is not such a file.
std::string NewestReleaseIn(std::string_view json);

}  // namespace ampify
