#include "beat_source.hpp"

#include <windows.h>

#include <cmath>
#include <functional>
#include <thread>
#include <utility>

#include "../../core/player/apple_web.hpp"
#include "../audio/audio_sharing.hpp"
#include "../system/win_common.hpp"
#include "../system/win_host.hpp"

namespace ampify::win {

namespace {

constexpr int kHttpOk = 200;

// "fr-FR": the storefront of the user's region; Storefront turns anything else into "us".
std::string UserStorefront() {
    const std::string locale = UserLocaleName();
    return appleweb::Storefront(locale.substr(locale.rfind('-') + 1));
}

std::optional<audio::BeatGrid> FetchGrid(const std::string& catalogId) {
    const appleweb::Fetch fetch{
        [](const std::string& url) { return SendHttps(L"GET", url, {}, {}); },
        [](const std::string& url, const HttpHeaders& headers) { return SendHttps(L"GET", url, {}, headers); }};
    const HttpResponse answer = appleweb::Analysis(fetch, UserStorefront(), {catalogId});
    const std::optional<Json> json = answer.status == kHttpOk ? Json::Parse(answer.text) : std::nullopt;
    const Json* items = json ? json->Find("items") : nullptr;
    if (!items) return std::nullopt;
    const Json* song = items->Find(catalogId);
    return song ? audio::GridFromAnalysis(*song) : audio::BeatGrid{};
}

void RunApart(std::function<void()> task) { std::thread(std::move(task)).detach(); }

bool MixHeard() {
    audio::SharedAudio* block = SharedAudioBlock();
    return block && block->mixHeardSinceMs.load() != 0;
}

}  // namespace

BeatSource::BeatSource() : m_songs(FetchGrid, RunApart) {}

// The song's grid, once the newest live hit was compared with it. m_lock is held.
std::shared_ptr<const audio::BeatGrid> BeatSource::Follow(const NowPlaying& now, const audio::BeatHit& live,
                                                          std::int64_t nowMs) {
    if (now.catalogId.empty() || MixHeard()) return nullptr;
    if (now.catalogId != m_song) {
        m_song = now.catalogId;
        m_offset.Restart();
        m_heard = live.count;
    }
    std::shared_ptr<const audio::BeatGrid> grid = m_songs.For(now.catalogId, nowMs);
    if (!grid || live.count == m_heard || !now.moving) return grid;
    m_heard = live.count;
    // A hit older than the last reading of the player may come from before a seek.
    if (live.atMs < now.atMs) {
        const double before = static_cast<double>(now.atMs - live.atMs) * now.rate;
        constexpr double kReadingMs = 250;  // the player is read four times a second
        if (before > kReadingMs) return grid;
        m_offset.Hear(*grid, static_cast<double>(now.positionMs) - before);
    } else {
        m_offset.Hear(*grid, static_cast<double>(now.PositionAt(live.atMs)));
    }
    return grid;
}

BeatReading BeatSource::Beat(bool sound, BeatWanted wanted) {
    const NowPlaying now = CurrentNowPlaying();
    const std::int64_t nowMs = SharedAudioNowMs();
    audio::SharedAudio* block = sound ? SharedAudioBlock() : nullptr;
    const audio::BeatHit live = block ? audio::ReadSharedBeat(*block) : audio::BeatHit{};
    std::optional<BeatReading> song;
    if (wanted == BeatWanted::Sound) {
        if (block && now.playing) audio::DemandShared(*block, nowMs);
    } else {
        std::lock_guard<std::mutex> guard(m_lock);
        if (auto grid = Follow(now, live, nowMs)) song = BeatFromSong(*grid, m_offset, now, nowMs);
        if (block && now.playing && (!song || !m_offset.Settled())) audio::DemandShared(*block, nowMs);
    }
    if (song) return *song;
    audio::SharedAudioReading heard;
    if (wanted == BeatWanted::Song || !block || !audio::ReadShared(*block, nowMs, heard)) return BeatFromSound({}, 0, 0, now, nowMs);
    return BeatFromSound(live, heard.tempo.bpm, heard.tempo.confidence, now, nowMs);
}

std::optional<BeatSource::SongHit> BeatSource::Hit(const audio::BeatHit& live, std::int64_t nowMs) {
    const NowPlaying now = CurrentNowPlaying();
    std::lock_guard<std::mutex> guard(m_lock);
    auto grid = Follow(now, live, nowMs);
    if (!grid) return std::nullopt;
    std::optional<audio::BeatHit> hit = HitFromSong(*grid, m_offset, now, nowMs);
    if (!hit) return std::nullopt;
    return SongHit{*hit, m_offset.Settled()};
}

BeatSource& InterfaceBeat() {
    static BeatSource* source = new BeatSource();
    return *source;
}

}  // namespace ampify::win
