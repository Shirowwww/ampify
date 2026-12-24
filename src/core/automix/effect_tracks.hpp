#pragma once
// The tracks Apple's processing tap has prepared its effects for. On a skip Apple Music can prepare the song that comes
// twice and then take one of the two back: its code keeps no count, and the song plays to its end without the Sound
// Enhancer or the equalizer (issue #5). The count kept here tells when a track heard has lost effects it still should
// have, and gives back what they were prepared with.

#include <array>
#include <cstddef>
#include <map>
#include <mutex>
#include <optional>
#include <utility>

namespace ampify::automix {

struct EffectSetup {
    long long maxFrames = 0;
    std::array<std::byte, 40> format{};  // an AudioStreamBasicDescription, as Apple gave it
};

class EffectTracks {
public:
    void Prepared(const void* tap, int track, const EffectSetup& setup) {
        std::lock_guard<std::mutex> guard(m_lock);
        Track& known = m_tracks[{tap, track}];
        known.setup = setup;
        known.owed++;
        known.ready = true;
    }

    void Unprepared(const void* tap, int track) {
        std::lock_guard<std::mutex> guard(m_lock);
        const auto found = m_tracks.find({tap, track});
        if (found == m_tracks.end()) return;
        found->second.ready = false;
        if (--found->second.owed <= 0) m_tracks.erase(found);
    }

    // For each block of a track, before its effects: what to prepare them with again, once, when they were lost.
    std::optional<EffectSetup> TakeLost(const void* tap, int track) {
        std::lock_guard<std::mutex> guard(m_lock);
        const auto found = m_tracks.find({tap, track});
        if (found == m_tracks.end() || found->second.ready) return std::nullopt;
        found->second.ready = true;
        return found->second.setup;
    }

private:
    struct Track {
        EffectSetup setup;
        int owed = 0;        // times prepared and not taken back
        bool ready = false;  // Apple's code holds its effects
    };
    std::mutex m_lock;
    std::map<std::pair<const void*, int>, Track> m_tracks;
};

}  // namespace ampify::automix
