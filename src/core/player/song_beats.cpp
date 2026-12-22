#include "song_beats.hpp"

#include <map>
#include <mutex>
#include <utility>

#include "apple_web.hpp"

namespace ampify {

namespace {

constexpr std::int64_t kRetryMs = 30000;
constexpr std::size_t kKept = 8;  // going back to the song before asks nothing

}  // namespace

struct SongBeats::State {
    struct Song {
        bool busy = false;
        bool known = false;
        std::int64_t askedMs = 0;
        std::shared_ptr<const audio::BeatGrid> grid;
    };
    std::mutex lock;
    std::map<std::string, Song> songs;
};

SongBeats::SongBeats(Fetch fetch, Run run)
    : m_fetch(std::move(fetch)), m_run(std::move(run)), m_state(std::make_shared<State>()) {}

std::shared_ptr<const audio::BeatGrid> SongBeats::For(const std::string& catalogId, std::int64_t nowMs) {
    if (appleweb::CatalogIds({catalogId}).empty()) return nullptr;
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        auto& songs = m_state->songs;
        if (songs.size() >= kKept && !songs.contains(catalogId)) {
            std::erase_if(songs, [](const auto& entry) { return !entry.second.busy; });
        }
        auto [found, fresh] = songs.try_emplace(catalogId);
        State::Song& song = found->second;
        if (song.known) return song.grid;
        if (song.busy || (!fresh && nowMs - song.askedMs < kRetryMs)) return nullptr;
        song.busy = true;
        song.askedMs = nowMs;
    }
    m_run([state = m_state, fetch = m_fetch, catalogId] {
        std::optional<audio::BeatGrid> grid = fetch(catalogId);
        std::lock_guard<std::mutex> guard(state->lock);
        State::Song& song = state->songs[catalogId];
        song.busy = false;
        song.known = grid.has_value();
        if (grid && !grid->beats.empty()) song.grid = std::make_shared<const audio::BeatGrid>(*std::move(grid));
    });
    return nullptr;
}

}  // namespace ampify
