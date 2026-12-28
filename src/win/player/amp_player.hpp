#pragma once

// Apple's own player object, AMP.Services.Player, reached from inside AppleMusic.exe through its private WinRT
// interfaces (slots and identifiers in src/core/player/amp_abi.hpp, with their evidence). Read: playing or paused, position,
// duration, title, artist, album, audio format, queue entry, cover and its colour, lyrics. Commands: PlayAsync, PauseAsync, SkipNextAsync,
// SkipPreviousAsync, only when the setting player.appleCommands allows them (see src/win/player/player_bridge.cpp). The
// volume is not set here (SetMainPlayerVolume does it), and never the DRM.
//
// Threads: every method runs on the JavaScript thread, in the multithreaded apartment. AMExclusive reads the same
// objects on the interface thread; Ampify reads them from its own thread first, as the plan of record asks, and
// keeps the reads short: scalars on every poll, strings only when the track changes or every 5 s. If the objects
// refuse a thread other than the interface's, activation fails with a clear log line and SMTC takes over.
//
// Not used in AMPLibraryAgent.exe: the player object lives in the interface process, and activating it elsewhere
// could build a second player.

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../core/player/amp_abi.hpp"
#include "../../core/extensions/host.hpp"
#include "../../core/player/lyrics.hpp"
#include "../../core/player/player_model.hpp"
#include "../xaml/winrt_abi.hpp"

namespace ampify::win {

class AmpPlayer {
public:
    // `lyricsRetryMs`: how long absent lyrics wait before they are looked for again. The tests shorten it.
    explicit AmpPlayer(unsigned long long lyricsRetryMs = 3000);
    ~AmpPlayer();
    AmpPlayer(const AmpPlayer&) = delete;
    AmpPlayer& operator=(const AmpPlayer&) = delete;

    // Reaches Player.Current. True once it answers; `failure` says why not, in simple words.
    bool Activate(std::string& failure);
    bool Active() const { return static_cast<bool>(m_player); }
    const std::string& ActivationPath() const { return m_how; }
    // True when the player accepted our PropertyChanged handlers (PlayerState and Player).
    bool Subscribed() const { return m_playerToken.has_value() || m_stateToken.has_value(); }
    // How many property change notifications Apple sent so far.
    unsigned Notifications() const { return m_changes->load(); }

    // The current state. nullopt when the player stopped answering: the object is dropped, and Active() is false.
    std::optional<AmpReading> Read();

    // The lyrics of the current track as Apple holds them, read when the track changes and again every few seconds
    // while absent (a bounded number of times). nullopt when there are none (yet).
    const std::optional<RawLyrics>& Lyrics() const { return m_lyrics; }

    // Play, Pause, Next, Previous and Seek (to `seekMs`) through IPlayer. False when the call fails or does not
    // complete within 3 s.
    bool Command(PlayerCommand command, int64_t seekMs = 0);

private:
    void Subscribe(const rt::Ref& object, std::optional<int64_t>& token, rt::Ref& source);
    void Unsubscribe(std::optional<int64_t>& token, rt::Ref& source);
    void Drop();
    // False when this Apple Music has no interface with the lyrics methods: nothing to retry.
    bool RequestLyrics(const rt::Ref& item) noexcept;

    rt::Ref m_player;  // AMP.Services.IPlayer
    const amp::PlayerLayout* m_layout = nullptr;  // its slots in this Apple Music
    std::string m_how;
    std::shared_ptr<std::atomic<unsigned>> m_changes = std::make_shared<std::atomic<unsigned>>(0);

    rt::Ref m_playerNotify;  // INotifyPropertyChanged of the player
    std::optional<int64_t> m_playerToken;
    rt::Ref m_stateObject;  // the PlayerState object we subscribed to
    rt::Ref m_stateNotify;
    std::optional<int64_t> m_stateToken;

    rt::Ref m_item;  // the NowPlayingItem whose strings are cached
    uint64_t m_itemQueueId = 0;
    unsigned long long m_stringsAt = 0;
    std::string m_title, m_artist, m_album, m_subtitle, m_sampleRate, m_bitDepth, m_catalogId;
    ArtworkReading m_artwork;

    std::optional<RawLyrics> m_lyrics;  // of the item in m_item
    rt::Ref m_syllable;                // GetLyricsAsync of the item, word-timed, while it runs
    bool m_wordsObtained = false;      // GetLyricsAsync answered for the item (or cannot be asked)
    int m_wordsTries = 0;              // GetLyricsAsync calls for the item
    int m_lyricsTries = 0;
    unsigned long long m_lyricsNextTry = 0;
    const unsigned long long m_lyricsRetryMs;
};

// Apple's play queue (AMP.Services.PlayQueue). Its collections feed Apple's queue panel and belong to the interface
// thread: call these there (src/win/xaml/ui_thread.hpp). Each fails cleanly, `failure` saying why in plain English.
inline constexpr size_t kMaxQueueEntries = 500;

// Every entry, section by section (history, current, added, next, autoplay), at most kMaxQueueEntries; `cut` is set
// when the queue holds more.
std::optional<std::vector<AmpQueueEntry>> ReadAppleQueue(std::string& failure, bool& cut);
// The IArtwork of the entry whose PlayQueueItemID is `itemId`, empty when it is gone or has no cover. Looked up among
// the covers ReadAppleQueue last met; an id missing from them walks the queue again, at most once a second.
rt::Ref QueuedArtwork(uint64_t itemId);
// Empties that lookup, for a test to start from nothing.
void ForgetQueuedArtworkForTests();
// Starts removing one entry (IPlayQueue.DeletePlayQueueItemsAsync): its IAsyncAction, empty on failure.
rt::Ref StartAppleQueueRemove(uint64_t itemId, std::string& failure);
// Starts moving one entry right before `anchorId` (IPlayQueue.MovePlayQueueItemsAsync): its IAsyncAction, empty on
// failure.
rt::Ref StartAppleQueueMove(uint64_t itemId, uint64_t anchorId, std::string& failure);

// Library playback, on the interface thread too; an item's descriptor comes from
// ContentDescriptorOf (amp_item.hpp).
// IContentDescriptor.MakeIdentifier: "DBID:0x...-PID:0x...-IKIND:eAlbum" for a library item, "" on failure.
std::string DescriptorIdentifier(const rt::Ref& descriptor);
// The first descriptor of Apple's JSON (DeserializeContentDescriptors), empty when there is none.
rt::Ref DescriptorFromJson(const std::string& json, std::string& failure);
// The other way (SerializeContentDescriptors): Apple's JSON for a list holding `descriptor` alone, empty on failure.
std::string DescriptorsJson(const rt::Ref& descriptor, std::string& failure);
// IPlayer.StartOrQueueLibraryPlaybackAsync: plays `container` (an album of the library) from `start` (one of its
// songs; empty for the first), shuffled or not. Its IAsyncAction, empty on failure.
rt::Ref StartLibraryPlayback(const rt::Ref& container, const rt::Ref& start, bool shuffle, std::string& failure);
// The same method with the QueueNext or QueueLater action: `song` (a song of the library) after the current one or
// at the end of the queue, as Apple's Play Next and Play Later do. Its IAsyncAction, empty on failure.
rt::Ref QueueLibrarySong(const rt::Ref& song, bool next, std::string& failure);

}  // namespace ampify::win
