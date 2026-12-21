#pragma once
// apple.lyricsEmphasis (src/core/ui/lyrics_emphasis.hpp, issue #16): Apple grows and lights up a word sung for a second
// or more. Its model marks the word at the moment it is sung, and its view reads the mark right after: Ampify answers
// that read with "no" for the words of the lines the setting leaves without the effect. The lyrics follower
// (src/win/lyrics/lyrics_fill.cpp) finds the views and lists their words.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../../core/ui/lyrics_emphasis.hpp"
#include "../xaml/winrt_abi.hpp"

namespace ampify::win {

// The words one view lists as left without the effect, listed again when its lines, the song or the setting change.
struct EmphasisMemo {
    rt::Ref lines;  // the view model's lines, as IVector<KaraokeLyricsLine>
    uint32_t count = 0;
    std::string trackKey;
    LyricsEmphasis mode = LyricsEmphasis::Always;
    std::vector<rt::Ref> silenced;  // held, so that no other word takes the address of one listed
    uint64_t nextLookMs = 0;
};

// What a look at a view's lines did, for the log.
struct EmphasisLook {
    size_t silenced = 0;  // words of the view left without the effect
    bool fresh = false;   // the lines, the song or the setting had changed since the look before
    std::string hook;     // the outcome of placing the hook, the first time a look needed it
};

// Any thread; the hook reads it at once, the followers list the words again at their next tick.
void SetLyricsEmphasis(LyricsEmphasis mode) noexcept;
LyricsEmphasis CurrentLyricsEmphasis() noexcept;

// Lists the words of one of Apple's lyrics views that the setting leaves without the effect: at once when its lines,
// the song or the setting changed, otherwise every few seconds. Its interface thread. nullopt when it did not look.
std::optional<EmphasisLook> FollowEmphasis(const winrt::Microsoft::UI::Xaml::FrameworkElement& view,
                                           const std::string& trackKey, uint64_t nowMs, EmphasisMemo& memo);
// Drops the words a view listed (a view that goes away).
void ForgetEmphasis(EmphasisMemo& memo);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
