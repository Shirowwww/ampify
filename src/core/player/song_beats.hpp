#pragma once

// The beat grid of the song playing, fetched from Apple's analysis (apple_web.hpp) the first time something asks for
// it: a theme with `on-song-beat`, a script with Ampify.music.beat(). Nothing is fetched otherwise.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "../audio/beat_grid.hpp"

namespace ampify {

class SongBeats {
public:
    // The grid of one song, blocking; without beats when Apple has none, nothing when Apple could not be reached.
    using Fetch = std::function<std::optional<audio::BeatGrid>(const std::string& catalogId)>;
    // Runs a task away from the caller, which is often the interface thread.
    using Run = std::function<void(std::function<void()>)>;

    SongBeats(Fetch fetch, Run run);

    // The grid of the song, or null while it is on its way, when Apple has none, and for an id that is not a catalog
    // one. Never waits. An unreachable Apple is asked again after a while. Any thread.
    std::shared_ptr<const audio::BeatGrid> For(const std::string& catalogId, std::int64_t nowMs);

private:
    struct State;
    Fetch m_fetch;
    Run m_run;
    std::shared_ptr<State> m_state;  // a fetch still running outlives this object
};

}  // namespace ampify
