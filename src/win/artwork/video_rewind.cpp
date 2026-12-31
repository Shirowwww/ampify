// Built with AMPIFY_WITH_XAML, like what gives it players.

#if defined(AMPIFY_WITH_XAML)

#include "video_rewind.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.Threading.h>

#include "../../core/ui/video_rewind.hpp"

namespace ampify::win {

namespace {

namespace playback = winrt::Windows::Media::Playback;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr milliseconds kSeekTime{500};  // the position may still be the old one for a moment after a rewind

struct Followed {
    winrt::weak_ref<playback::MediaPlayer> player;
    // Read and written by Look alone, one at a time.
    Clock::time_point rewound{};
    Clock::time_point seen{};  // when it was at `position`; empty: not playing then, or just sent back
    milliseconds position{};
    milliseconds duration{};  // the one `end` was learned for
    milliseconds end{};
    bool released = false;  // since it was paused
};

struct Players {
    std::mutex mutex;  // never held while a player is asked something: Media Foundation can make its caller wait
    std::vector<std::shared_ptr<Followed>> followed;
    bool looking = false;  // a timer is set, or Look runs
};

// Never destroyed: a timer's thread may still use it while the process ends.
Players& All() {
    static Players* players = new Players;
    return *players;
}

// Each start after a pause keeps about 3 MB of video memory too, and Apple pauses every card of a page each time its
// window is hidden. Turning the frame server on and off gives all of it back; the picture on screen does not change.
void ReleaseWhilePaused(Followed& entry, const playback::MediaPlayer& player) {
    if (entry.released || player.IsVideoFrameServerEnabled()) return;
    player.IsVideoFrameServerEnabled(true);
    player.IsVideoFrameServerEnabled(false);
    entry.released = true;
}

// Where the video ends, from the duration it announces and from what was seen of it.
milliseconds EndOf(Followed& entry, milliseconds duration, milliseconds position, Clock::time_point now) {
    if (entry.duration != duration) {
        entry.duration = duration;
        entry.end = duration;
    } else if (entry.seen != Clock::time_point{}) {
        const auto elapsed = std::chrono::duration_cast<milliseconds>(now - entry.seen);
        entry.end = std::min(entry.end, ui::RealEnd(duration, entry.position, elapsed, position));
    }
    entry.seen = now;
    entry.position = position;
    return entry.end;
}

// Goes back to the start when it is time. Returns when to look again.
milliseconds LookAt(Followed& entry, const playback::MediaPlayer& player) {
    const Clock::time_point now = Clock::now();
    if (now - entry.rewound < kSeekTime) return kSeekTime;
    const playback::MediaPlaybackSession session = player.PlaybackSession();
    const playback::MediaPlaybackState state = session.PlaybackState();
    const bool loops = player.IsLoopingEnabled();  // a music video does not, and is left alone
    if (!loops || state != playback::MediaPlaybackState::Playing) {
        entry.seen = {};
        if (loops && state == playback::MediaPlaybackState::Paused) ReleaseWhilePaused(entry, player);
        return ui::kLatestCheck;
    }
    entry.released = false;
    const milliseconds position = std::chrono::duration_cast<milliseconds>(session.Position());
    const milliseconds duration = std::chrono::duration_cast<milliseconds>(session.NaturalDuration());
    const ui::RewindCheck check = ui::CheckRewind(EndOf(entry, duration, position, now), position);
    if (check.rewind) {
        session.Position(winrt::Windows::Foundation::TimeSpan::zero());
        entry.rewound = now;
        entry.seen = {};
    }
    return check.next;
}

void Look() noexcept;

// False when Windows refused the timer.
bool LookIn(milliseconds wait) noexcept {
    try {
        winrt::Windows::System::Threading::ThreadPoolTimer::CreateTimer([](auto&&) noexcept { Look(); }, wait);
        return true;
    } catch (...) {
        return false;
    }
}

// On a thread of the pool, so that neither the interface nor the videos wait for each other.
void Look() noexcept {
    Players& all = All();
    try {
        std::vector<std::shared_ptr<Followed>> followed;
        {
            std::lock_guard lock(all.mutex);
            followed = all.followed;
        }
        milliseconds next = ui::kLatestCheck;
        std::vector<std::shared_ptr<Followed>> gone;
        for (const std::shared_ptr<Followed>& entry : followed) {
            try {
                const playback::MediaPlayer player = entry->player.get();
                if (player) next = std::min(next, LookAt(*entry, player));
                else gone.push_back(entry);
            } catch (...) {
                // Closed, or not ready for a moment: followed until it is gone.
            }
        }
        std::lock_guard lock(all.mutex);
        std::erase_if(all.followed, [&](const auto& entry) { return std::ranges::find(gone, entry) != gone.end(); });
        all.looking = !all.followed.empty() && LookIn(next);
    } catch (...) {
        std::lock_guard lock(all.mutex);
        all.looking = false;  // the next player given starts it again
    }
}

}  // namespace

void RewindBeforeEnd(const playback::MediaPlayer& player) noexcept {
    try {
        if (!player) return;
        Players& all = All();
        std::lock_guard lock(all.mutex);
        const bool known = std::ranges::any_of(all.followed, [&](const auto& entry) { return entry->player.get() == player; });
        if (!known) {
            auto entry = std::make_shared<Followed>();
            entry->player = winrt::make_weak(player);
            all.followed.push_back(std::move(entry));
        }
        if (!all.looking) all.looking = LookIn(ui::kSoonestCheck);
    } catch (...) {
        // The video then loops as Windows does it.
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
