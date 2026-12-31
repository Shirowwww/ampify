#pragma once

// Windows keeps about 2 MB of video memory each time a MediaPlayer reaches the end of its video and starts again, and
// gives it back only when the player closes. Apple's home page plays a dozen looping cards, seen on screen or not: left
// open, it fills a 12 GB graphics card in under two hours, and Apple Music stops answering (seen 30/12/2026, with
// Ampify and without). A player sent back to its start just before the end keeps nothing. A start after a pause keeps as
// much, given back here during the next pause.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Windows.Media.Playback.h>

namespace ampify::win {

// Follows the player until it is gone: while it plays and loops, it goes back to its start just before its end. The
// player is not kept alive. Giving the same one again changes nothing. Any thread.
void RewindBeforeEnd(const winrt::Windows::Media::Playback::MediaPlayer& player) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
