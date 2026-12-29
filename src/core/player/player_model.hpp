#pragma once

// The portable half of the Windows player (src/win/player/player_bridge.*): what the raw readings of Apple's player
// (AMP.Services.Player) and of the Windows media controls (SMTC) become in a PlayerSnapshot, and which way a command
// goes. No Windows API here, so that the Linux tests cover it.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../extensions/host.hpp"
#include "player_queue.hpp"

namespace ampify {

// The cover of the item, as IArtwork gives it. Every field may be missing.
struct ArtworkReading {
    std::string uri;       // IArtwork.get_Uri, often a template with {w}, {h}, {c} and {f}
    std::string format;    // "jpg", "png"...
    std::string cropCode;  // IArtwork.GetCropCode, "bb", "cc"...
    double width = 0;
    double height = 0;
    bool hasColor = false;  // get_BGColor answered
    uint8_t alpha = 0, red = 0, green = 0, blue = 0;
};

// The https address of the cover at about 1000 px: the template filled in, or the address as it is when it has no
// placeholder. Empty for anything that is not an https address.
std::string ArtworkAddress(const ArtworkReading& artwork);
// "#RRGGBB" from the colour, or empty when Apple gave none (a fully transparent black counts as none).
std::string ArtworkColorHex(const ArtworkReading& artwork);

// Apple's public catalog lookup of a song by its catalog id, in a storefront ("FR"); empty for an id that is not digits
// or a storefront that is not two letters.
std::string CatalogLookupAddress(const std::string& catalogId, const std::string& storefront);
// The catalog's cover at `pixels` square (rounded up to a hundred, 600 to 3000) from the lookup's `artworkUrl100`
// (https://...mzstatic.com/.../100x100bb.jpg); empty for any other address.
std::string CatalogCoverAddress(const std::string& artworkUrl100, double pixels);

// The size an address CatalogCoverAddress accepts asks for: 270 by 360 for ".../270x360bb.jpg". Nothing for another.
struct CoverSize {
    int width = 0;
    int height = 0;
};
std::optional<CoverSize> CatalogCoverSize(const std::string& address);

// What src/win/player/amp_player.cpp reads from AMP.Services.Player, as raw values.
struct AmpReading {
    bool playing = false;
    bool paused = false;
    bool hasItem = false;  // a NowPlayingItem exists
    bool placeholder = false;
    std::string title;  // INowPlayingItem.Name
    std::string artist;
    std::string album;
    std::string subtitle;  // INowPlayingItem.Subtitle, "Artist \u2014 Album"
    int64_t positionRaw = 0;  // INowPlayingItem.CurrentPosition, in the unit given by AmpTimeUnit
    int64_t durationRaw = 0;
    int32_t audioFormat = 0;  // amp::AudioFormat
    std::string sampleRate;   // INowPlayingItem.AudioFormatSampleRate as Apple writes it ("192 kHz"), may be empty
    std::string bitDepth;     // INowPlayingItem.AudioFormatBitDepth ("24-bit"), empty when Apple does not know it
    int32_t explicitState = 0;  // amp::ExplicitState
    std::string catalogId;    // the item's content descriptor AdamId, empty for a song that is not in the catalog
    uint64_t queueItemId = 0;
    ArtworkReading artwork;
    bool lyricsAvailable = false;  // ILyricsInfo.HaveLyrics said yes and the text was read
};

// One entry of Apple's play queue, as src/win/player/amp_player.cpp reads it.
struct AmpQueueEntry {
    uint64_t id = 0;          // IPlayQueueItem.PlayQueueItemID
    int32_t sectionKind = 0;  // AMP.Services.PlayQueueSectionKind of the entry's section
    std::string title;        // ITitledComponent.Title
    std::string subtitle;     // IPlayQueueItem.Subtitle, the artist
    int64_t durationRaw = 0;  // IPlayQueueItem.Duration, in kQueueDurationUnit
    std::string catalogId;    // IContentDescriptor.AdamId, empty for a file that is not in the catalog
    uint64_t libraryId = 0;   // the persistent id of the song in the user's library, 0 when it is not there
    ArtworkReading artwork;   // ILockup.Artwork of the PlayQueueItem; every field may be missing
    bool hasArtwork = false;  // ILockup.Artwork gave an IArtwork, whatever its fields
};

// What src/win/player/smtc_session.cpp reads from the Apple Music session of the Windows media controls.
struct SmtcReading {
    int32_t status = 0;  // GlobalSystemMediaTransportControlsSessionPlaybackStatus: 4 playing, 5 paused
    std::string title;
    std::string artist;
    std::string album;
    int64_t startTicks = 0;  // TimeSpan, 100 ns
    int64_t endTicks = 0;
    int64_t positionTicks = 0;
    int64_t lastUpdated = 0;  // DateTime of the position, 100 ns since 1601 (FILETIME)
    int64_t now = 0;          // the same clock, when the reading was taken
};

inline constexpr int32_t kSmtcPlaying = 4;
inline constexpr int32_t kSmtcPaused = 5;

// The unit of INowPlayingItem.CurrentPosition and Duration, declared Int64 in the winmd without a unit.
enum class AmpTimeUnit { Unknown, Seconds, Milliseconds, Ticks100ns };

// Guesses the unit from a duration. With the SMTC duration of the same track (in ms), the closest unit wins; without
// it, a song is assumed to last between 20 s and 10 h. Unknown when the duration is 0.
AmpTimeUnit DetectAmpTimeUnit(int64_t durationRaw, std::optional<int64_t> smtcDurationMs);
int64_t AmpTimeToMs(int64_t raw, AmpTimeUnit unit);
const char* AmpTimeUnitName(AmpTimeUnit unit);

// The unit of IPlayQueueItem.Duration, measured on Apple Music 1.1792. It is another
// property than the player item's, whose unit is still learned at run time, so neither is taken for the other.
inline constexpr AmpTimeUnit kQueueDurationUnit = AmpTimeUnit::Milliseconds;

// What Ampify.player.queue.list() gives for an entry of Apple's queue, its artwork as ArtworkAddress makes it.
QueueItem QueueItemFromAmp(const AmpQueueEntry& entry);

// A stable id for a track from its title, artist and album: "t-" and 16 hexadecimal characters. The same song gives
// the same id whatever the source (Apple's player or SMTC), so an element can keep per-track data.
std::string TrackIdOf(const std::string& title, const std::string& artist, const std::string& album);

std::string VariantOfAudioFormat(int32_t format);
bool IsAtmosFormat(int32_t format);
bool IsLosslessFormat(int32_t format);
// "explicit", "clean", or "" when Apple says neither (amp::ExplicitState).
std::string ContentRatingOf(int32_t explicitState);

// The numbers in Apple's text of the stream's format: "192 kHz" or "44,1 kHz" -> 192000 and 44100 Hz (a bare number
// under 1000 is in kHz), "24-bit" -> 24. 0 when the text holds no plausible value.
int ParseSampleRateHz(const std::string& text);
int ParseBitDepth(const std::string& text);

// Apple Music writes "Artist \u2014 Album" where one line holds both (its subtitle, and its media session's artist):
// the two parts, or the text and an empty album when there is no separator.
std::pair<std::string, std::string> SplitArtistAlbum(const std::string& text);

PlayerSnapshot SnapshotFromAmp(const AmpReading& reading, AmpTimeUnit unit);

// The position of Apple's player. Apple's item moves its CurrentPosition about once a second while the song is heard,
// and leaves it still (0 at first) while the song loads or the stream stalls, though its state says playing. The
// clock counts on from the last value that changed, for two seconds at most, and invents no time before the first.
// Without Apple's value, a seek or the line Apple's lyrics view lights up (src/win/player/player_bridge.cpp) is counted on.
class PositionClock {
public:
    // The position to report for `track` at `nowMs` (any steady clock in ms), given what Apple reported, counted on at
    // the player's `rate` between Apple's updates.
    int64_t Next(const std::string& track, bool playing, int64_t reportedMs, int64_t durationMs, int64_t nowMs,
                 double rate = 1);
    // A seek made through Ampify, or the line Apple's lyrics view lights up.
    void Seeked(int64_t positionMs, int64_t nowMs);
    // The song is heard moving: playing, and its position learnt lately (what the karaoke counts on with).
    bool Moving(int64_t nowMs) const;

private:
    int64_t Position(int64_t nowMs) const;

    std::string m_track;
    int64_t m_baseMs = 0;        // the position last learnt
    int64_t m_learntMs = -1;     // when, on the caller's clock; -1 while nothing is learnt for this track
    int64_t m_lastReported = 0;  // Apple's last value, to tell when it changes
    bool m_fromApple = false;    // the base is Apple's value (renewed every second), not a seek or a line
    bool m_playing = false;
    double m_rate = 1;
};
// The position moves on between two SMTC updates while playing: it is extrapolated to `now`, and kept within the
// track.
PlayerSnapshot SnapshotFromSmtc(const SmtcReading& reading, double rate = 1);

// SMTC's length in ms of the track titled `title`, what settles the unit of Apple's times; nullopt when SMTC shows
// another track or no length.
std::optional<int64_t> SmtcLengthMsOf(const SmtcReading& smtc, const std::string& title);
// Apple's item sometimes leaves the artist and album empty: the media session of the same track has them, as
// "Artist — Album" in its artist. Fills `track` from `smtc` when that is the case; the track id is kept.
void FillArtistAlbumFromSmtc(TrackInfo& track, const SmtcReading& smtc);

enum class CommandRoute {
    Apple,     // IPlayer.PlayAsync and the others, in Apple Music's process
    Smtc,      // the Windows media controls, from any process
    MediaKey,  // a media key, as from a keyboard
};

struct CommandStep {
    CommandRoute route;
    // For MediaKey: the key. Play and pause share one toggle key, so it is only sent when the state is known.
    enum class Key { None, PlayPause, Next, Previous } key = Key::None;
};

struct RouteAvailability {
    bool apple = false;      // AMP.Services.Player activated, and its commands allowed (setting player.appleCommands)
    bool smtc = false;       // the Apple Music session of SMTC was found
    bool mediaKeys = false;  // SendInput is possible (Windows)
};

struct CommandPlan {
    bool alreadyDone = false;  // play while playing, pause while paused: nothing to do, the answer is yes
    std::vector<CommandStep> steps;  // tried in order, until one is accepted
    int64_t seekMs = 0;              // for Seek: the position, kept within the track when its duration is known
};

// `known` is the last snapshot. Its source tells whether the state can be trusted (empty: unknown).
CommandPlan PlanCommand(PlayerCommand command, int64_t seekMs, const PlayerSnapshot& known,
                        const RouteAvailability& available);

const char* CommandName(PlayerCommand command);
const char* RouteName(CommandRoute route);

}  // namespace ampify
