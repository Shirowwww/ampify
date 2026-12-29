// The ABI of AMP.Services.Player follows AMExclusive (https://github.com/AntiOblivionis/AMExclusive, MIT,
// src/ApplePlayback.h), reused with its owner's permission; the slots are checked against tests/data/apple/winmd.

#include "amp_player.hpp"

#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "../../core/library/album_tracks.hpp"
#include "../../core/player/amp_abi.hpp"
#include "amp_item.hpp"
#include "../system/win_common.hpp"

namespace ampify::win {

namespace {

namespace slot = amp::slot;

const GUID kIidPlayerStatics = rt::GuidOf(amp::kIidPlayerStatics);
const GUID kIidPlayerState = rt::GuidOf(amp::kIidPlayerState);
const GUID kIidNotifyPropertyChanged = rt::GuidOf(amp::kIidNotifyPropertyChanged);
const GUID kIidPropertyChangedHandler = rt::GuidOf(amp::kIidPropertyChangedHandler);

// INotifyPropertyChanged (Microsoft.UI.Xaml.Data); add_PropertyChanged takes (handler, token*).
constexpr int kAddPropertyChangedSlot = 6;
constexpr int kRemovePropertyChangedSlot = 7;

constexpr DWORD kCommandTimeoutMs = 3000;
constexpr unsigned long long kStringsEveryMs = 5000;
// Apple may fetch the lyrics some seconds after a track starts, or later (when its lyrics panel opens).
// 200 tries, 3 s apart: the lyrics are looked for during 10 minutes.
constexpr int kLyricsMaxTries = 200;
// GetLyricsAsync starts a download in Apple's player: a song without word-timed lyrics is asked three times, not for
// 10 minutes.
constexpr int kWordsMaxTries = 3;

// Windows.UI.Color, which IArtwork.get_BGColor writes through its out pointer (four bytes, by value).
struct WinRtColor {
    uint8_t a = 0, r = 0, g = 0, b = 0;
};

// The fields of an Artwork object (1.1792). Every call survives a null object, a refused QueryInterface or a failed
// getter: the field stays empty. Getters only, never a put_*.
ArtworkReading ReadArtworkObject(const rt::Ref& object) {
    ArtworkReading out;
    rt::Ref artwork;
    if (!object || !rt::Query(object, rt::GuidOf(amp::kIidArtwork), artwork)) return out;

    WinRtColor color;
    out.hasColor = SUCCEEDED(rt::CallSlot(artwork, slot::kArtworkBgColor, &color));
    out.alpha = color.a;
    out.red = color.r;
    out.green = color.g;
    out.blue = color.b;
    out.format = rt::ReadString(artwork, slot::kArtworkFormat);
    out.cropCode = rt::ReadString(artwork, slot::kArtworkCropCode);
    double height = 0, width = 0;
    if (SUCCEEDED(rt::CallSlot(artwork, slot::kArtworkHeight, &height))) out.height = height;
    if (SUCCEEDED(rt::CallSlot(artwork, slot::kArtworkWidth, &width))) out.width = width;

    // get_Uri gives a Windows.Foundation.Uri, read through IUriRuntimeClass.
    rt::Ref uriObject, uri;
    if (SUCCEEDED(rt::CallSlot(artwork, slot::kArtworkUri, uriObject.Put())) && uriObject &&
        rt::Query(uriObject, rt::GuidOf(amp::kIidUriRuntimeClass), uri)) {
        out.uri = rt::ReadString(uri, slot::kUriAbsoluteUri);
    }
    return out;
}

ArtworkReading ReadArtwork(const rt::Ref& item) {
    rt::Ref object;
    if (FAILED(rt::CallSlot(item, slot::kItemArtwork, object.Put()))) return {};
    return ReadArtworkObject(object);
}

// The lyrics an ILyricsInfo holds, or nullopt while it has none.
std::optional<RawLyrics> ReadLyricsInfo(const rt::Ref& object) {
    rt::Ref info;
    if (!object || !rt::Query(object, rt::GuidOf(amp::kIidLyricsInfo), info)) return std::nullopt;
    unsigned char have = 0;  // HaveLyrics: a WinRT Boolean, one byte
    if (FAILED(rt::CallSlot(info, slot::kLyricsHaveLyrics, &have)) || have == 0) return std::nullopt;

    RawLyrics raw;
    raw.ttml = rt::ReadString(info, slot::kLyricsTtml);
    raw.staticText = rt::ReadString(info, slot::kLyricsStatic);
    raw.language = rt::ReadString(info, slot::kLyricsLanguage);
    if (raw.ttml.empty() && raw.staticText.empty()) return std::nullopt;
    return raw;
}

// The lyrics of an INowPlayingItem, read through the layout it answered to.
std::optional<RawLyrics> ReadLyrics(const rt::Ref& item, const amp::NowPlayingItemLayout& layout) {
    rt::Ref object;
    if (layout.lyricsInfo < 0) return std::nullopt;
    if (FAILED(rt::CallSlot(item, layout.lyricsInfo, object.Put())) || !object) return std::nullopt;
    return ReadLyricsInfo(object);
}

// Word-timed TTML: Apple's syllable lyrics, which its own karaoke view lights word by word.
bool TimedByWord(const RawLyrics& raw) { return raw.ttml.find("timing=\"Word\"") != std::string::npos; }

}  // namespace

AmpPlayer::AmpPlayer(unsigned long long lyricsRetryMs) : m_lyricsRetryMs(lyricsRetryMs) {}

AmpPlayer::~AmpPlayer() { Drop(); }

void AmpPlayer::Drop() {
    Unsubscribe(m_playerToken, m_playerNotify);
    Unsubscribe(m_stateToken, m_stateNotify);
    m_stateObject.Reset();
    m_item.Reset();
    m_player.Reset();
    m_layout = nullptr;
}

bool AmpPlayer::Activate(std::string& failure) {
    if (m_player) return true;
    rt::Ref statics;
    rt::Activation activation = rt::GetActivationFactory(L"AMP.Services.Player", kIidPlayerStatics, statics);
    if (FAILED(activation.result)) {
        failure = "factory not found (" + activation.how + ", code " + HresultText(activation.result) + ")";
        return false;
    }
    // Apple's own player, the one the interface uses. It is never constructed.
    rt::Ref current;
    HRESULT hr = rt::CallSlot(statics, slot::kPlayerStaticsCurrent, current.Put());
    if (FAILED(hr) || !current) {
        failure = FAILED(hr) ? "Player.Current failed (code " + HresultText(hr) + ")" : "Player.Current is still empty";
        return false;
    }
    // The identifier of IPlayer is a hash of its methods (src/core/player/amp_abi.hpp): if Apple changed them, this fails.
    m_layout = rt::QueryLayout(current, amp::kPlayerLayouts, m_player);
    if (!m_layout) {
        failure = "IPlayer missing: this version of Apple Music changed the player interface";
        return false;
    }
    m_how = activation.how;
    Subscribe(m_player, m_playerToken, m_playerNotify);
    return true;
}

void AmpPlayer::Subscribe(const rt::Ref& object, std::optional<int64_t>& token, rt::Ref& source) {
    Unsubscribe(token, source);
    rt::Ref notify;
    if (!rt::Query(object, kIidNotifyPropertyChanged, notify)) return;
    auto* handler = new rt::ChangeCounter(kIidPropertyChangedHandler, m_changes);
    int64_t value = 0;
    HRESULT hr = rt::CallSlot(notify, kAddPropertyChangedSlot, static_cast<IUnknown*>(handler), &value);
    handler->Release();  // the event source keeps its own reference
    if (SUCCEEDED(hr)) {
        token = value;
        source = notify;
    }
}

void AmpPlayer::Unsubscribe(std::optional<int64_t>& token, rt::Ref& source) {
    if (token && source) rt::CallSlot(source, kRemovePropertyChangedSlot, *token);
    token.reset();
    source.Reset();
}

std::optional<AmpReading> AmpPlayer::Read() {
    if (!m_player) return std::nullopt;
    AmpReading reading;

    rt::Ref stateObject;
    HRESULT hr = rt::CallSlot(m_player, slot::kPlayerPlayerState, stateObject.Put());
    if (FAILED(hr)) {
        Drop();
        return std::nullopt;
    }
    rt::Ref state;
    if (rt::Query(stateObject, kIidPlayerState, state)) {
        unsigned char playing = 0, paused = 0;  // WinRT Boolean: one byte
        rt::CallSlot(state, slot::kStateIsPlaying, &playing);
        rt::CallSlot(state, slot::kStateIsPaused, &paused);
        reading.playing = playing != 0;
        reading.paused = paused != 0;
        if (!stateObject.SameObject(m_stateObject)) {
            m_stateObject = stateObject;
            Subscribe(stateObject, m_stateToken, m_stateNotify);
        }
    }

    // Null while nothing is loaded.
    rt::Ref itemObject;
    rt::Ref item;
    const amp::NowPlayingItemLayout* itemLayout = nullptr;
    if (SUCCEEDED(rt::CallSlot(m_player, slot::kPlayerNowPlayingItem, itemObject.Put())) &&
        (itemLayout = rt::QueryLayout(itemObject, amp::kNowPlayingItemLayouts, item)) != nullptr) {
        reading.hasItem = true;
        unsigned char placeholder = 0;
        rt::CallSlot(item, slot::kItemIsPlaceholder, &placeholder);
        reading.placeholder = placeholder != 0;
        rt::CallSlot(item, slot::kItemCurrentPosition, &reading.positionRaw);
        rt::CallSlot(item, slot::kItemDuration, &reading.durationRaw);
        rt::CallSlot(item, slot::kItemAudioFormat, &reading.audioFormat);
        rt::CallSlot(item, slot::kItemExplicitState, &reading.explicitState);
        rt::CallSlot(item, itemLayout->playQueueItemId, &reading.queueItemId);

        // The strings are copied by Apple's getters while the interface thread may replace them: they are read
        // only when the item changes, and every 5 s for late metadata.
        unsigned long long now = GetTickCount64();
        bool changed = !itemObject.SameObject(m_item) || reading.queueItemId != m_itemQueueId;
        bool stringsDue = changed || now - m_stringsAt >= kStringsEveryMs;
        if (changed) {
            m_lyrics.reset();
            m_lyricsTries = 0;
            m_lyricsNextTry = 0;
            m_wordsTries = 0;
            m_wordsObtained = !RequestLyrics(itemObject);
        }
        bool lyricsDue = !m_lyrics && m_lyricsTries < kLyricsMaxTries && now >= m_lyricsNextTry;

        if (stringsDue) {
            m_title = rt::ReadString(item, slot::kItemName);
            m_artist = rt::ReadString(item, slot::kItemArtist);
            m_album = rt::ReadString(item, slot::kItemAlbum);
            m_subtitle = rt::ReadString(item, slot::kItemSubtitle);
            m_sampleRate = rt::ReadString(item, slot::kItemAudioFormatSampleRate);
            m_bitDepth = rt::ReadString(item, slot::kItemAudioFormatBitDepth);
            rt::Ref descriptor = ContentDescriptorOf(itemObject);
            m_catalogId = descriptor ? rt::ReadString(descriptor, slot::kDescriptorAdamId) : std::string();
            m_artwork = itemLayout->hasArtwork ? ReadArtwork(item) : ArtworkReading{};
            m_item = itemObject;
            m_itemQueueId = reading.queueItemId;
            m_stringsAt = now;
        }
        // The word-timed lyrics asked for at the item's start, once Apple has them: they take the place of the item's
        // own, which are often timed by line only.
        if (m_syllable && rt::StateOf(m_syllable) != rt::AsyncState::Running) {
            rt::Ref result;
            if (rt::StateOf(m_syllable) == rt::AsyncState::Completed &&
                SUCCEEDED(rt::CallSlot(m_syllable, rt::kAsyncGetResultsSlot, result.Put()))) {
                std::optional<RawLyrics> words = ReadLyricsInfo(result);
                if (words) {
                    m_wordsObtained = true;
                    if (TimedByWord(*words) || !m_lyrics) m_lyrics = std::move(words);
                }
            }
            m_syllable.Reset();
        }
        // The word-timed request that failed or came back empty is made again at the item lyrics' retry times,
        // kWordsMaxTries in all; the first request of an item is already running this tick.
        const bool wordsDue = !changed && !m_wordsObtained && !m_syllable && m_wordsTries < kWordsMaxTries &&
                              now >= m_lyricsNextTry;
        lyricsDue = lyricsDue && !m_lyrics;
        if (lyricsDue || wordsDue) {
            ++m_lyricsTries;
            m_lyricsNextTry = now + m_lyricsRetryMs;
            if (lyricsDue) {
                if (itemLayout->lyricsInfo >= 0) m_lyrics = ReadLyrics(item, *itemLayout);
                else m_lyricsTries = kLyricsMaxTries;
            }
            if (wordsDue) m_wordsObtained = !RequestLyrics(itemObject);
        }
        reading.title = m_title;
        reading.artist = m_artist;
        reading.album = m_album;
        reading.subtitle = m_subtitle;
        reading.sampleRate = m_sampleRate;
        reading.bitDepth = m_bitDepth;
        reading.catalogId = m_catalogId;
        reading.artwork = m_artwork;
        reading.lyricsAvailable = m_lyrics.has_value();
    } else {
        m_item.Reset();
        m_artwork = ArtworkReading{};
        m_lyrics.reset();
        m_syllable.Reset();
    }
    return reading;
}

// The item's word-timed lyrics, asked by its descriptor (GetLyricsAsync) as Apple's karaoke view does: the answer is a
// lyrics info of its own. GetNowPlayingLyricsAsync is left to Apple's lyrics panes, which call it when they open: made
// from this thread at every song too, it could race with theirs. The item's own lyrics still fill in once a pane has
// loaded them, and the next reads pick them up. False when nothing can be asked.
bool AmpPlayer::RequestLyrics(const rt::Ref& item) noexcept {
    m_syllable.Reset();
    // The 1.1540 layout does not know GetLyricsAsync.
    if (!m_player || !m_layout || m_layout->lyricsAsync < 0) return false;
    rt::Ref descriptor = ContentDescriptorOf(item);
    if (!descriptor) return false;
    ++m_wordsTries;
    rt::CallSlot(m_player, m_layout->lyricsAsync, descriptor.Get(), slot::kLyricsSourceStoreSyllable, m_syllable.Put());
    return true;
}

bool AmpPlayer::Command(PlayerCommand command, int64_t seekMs) {
    if (!m_player || !m_layout) return false;
    int method = 0;
    switch (command) {
        case PlayerCommand::Play: method = m_layout->playAsync; break;
        case PlayerCommand::Pause: method = m_layout->pauseAsync; break;
        case PlayerCommand::Next: method = m_layout->skipNextAsync; break;
        case PlayerCommand::Previous: method = m_layout->skipPreviousAsync; break;
        case PlayerCommand::Seek: method = m_layout->setPositionAsync; break;
    }
    // The winmd list gives the names, not the parameters: play, pause, next and previous take none and return an
    // asynchronous action, which is why player.appleCommands is off by default until the PC confirms them.
    rt::Ref operation;
    // A TimeSpan, so 100 ns ticks whatever unit CurrentPosition is read in (an Int64 the winmd leaves without one);
    // passed by value, and scrubbing false is a jump, not a drag of the scrubber.
    HRESULT hr = command == PlayerCommand::Seek
                     ? rt::CallSlot(m_player, method, MsToTicks(seekMs), static_cast<unsigned char>(0), operation.Put())
                     : rt::CallSlot(m_player, method, operation.Put());
    if (FAILED(hr)) return false;
    return !operation || rt::Wait(operation, kCommandTimeoutMs);
}

namespace {

// IPlayQueue of PlayQueue.Current, or empty with `failure`.
rt::Ref CurrentPlayQueue(std::string& failure) {
    rt::Ref statics, current, queue;
    rt::Activation activation =
        rt::GetActivationFactory(L"AMP.Services.PlayQueue", rt::GuidOf(amp::kIidPlayQueueStatics), statics);
    if (FAILED(activation.result)) {
        failure = "AMP.Services.PlayQueue not found (code " + HresultText(activation.result) + ")";
        return {};
    }
    if (FAILED(rt::CallSlot(statics, slot::kPlayQueueStaticsCurrent, current.Put())) || !current) {
        failure = "PlayQueue.Current is empty";
        return {};
    }
    // The identifier is a hash of the interface's methods (src/core/player/amp_abi.hpp): a changed queue fails here.
    if (!rt::Query(current, rt::GuidOf(amp::kIidPlayQueue), queue)) {
        failure = "IPlayQueue missing: this version of Apple Music changed the queue interface";
        return {};
    }
    return queue;
}

// The elements of an IVector<IComponentModel>, which Apple's observable vectors also answer. At most `limit`;
// nullopt when the collection is not such a vector.
std::optional<std::vector<rt::Ref>> ComponentModels(const rt::Ref& collection, size_t limit) {
    std::vector<rt::Ref> out;
    rt::Ref vector;
    UINT32 size = 0;
    if (!rt::Query(collection, rt::GuidOf(amp::kIidVectorOfComponentModel), vector) ||
        FAILED(rt::CallSlot(vector, rt::kVectorSizeSlot, &size))) {
        return std::nullopt;
    }
    for (UINT32 i = 0; i < size && out.size() < limit; i++) {
        rt::Ref element;
        if (SUCCEEDED(rt::CallSlot(vector, rt::kVectorGetAtSlot, i, element.Put())) && element) {
            out.push_back(std::move(element));
        }
    }
    return out;
}

// The cover Apple's Up Next pane shows for a queue entry (ILockup.get_Artwork). Empty without.
rt::Ref QueueEntryArtwork(const rt::Ref& model) {
    rt::Ref lockup, object, artwork;
    if (!rt::Query(model, rt::GuidOf(amp::kIidLockup), lockup) ||
        FAILED(rt::CallSlot(lockup, slot::kLockupArtwork, object.Put())) || !object ||
        !rt::Query(object, rt::GuidOf(amp::kIidArtwork), artwork)) {
        return {};
    }
    return artwork;
}

std::optional<AmpQueueEntry> ReadQueueEntry(const rt::Ref& model, int32_t sectionKind, rt::Ref& artworkOut) {
    rt::Ref item, titled;
    if (!rt::Query(model, rt::GuidOf(amp::kIidPlayQueueItem), item)) return std::nullopt;
    AmpQueueEntry entry;
    entry.sectionKind = sectionKind;
    if (FAILED(rt::CallSlot(item, slot::kQueueItemId, &entry.id))) return std::nullopt;
    entry.subtitle = rt::ReadString(item, slot::kQueueItemSubtitle);
    rt::CallSlot(item, slot::kQueueItemDuration, &entry.durationRaw);
    if (rt::Query(model, rt::GuidOf(amp::kIidTitledComponent), titled)) {
        entry.title = rt::ReadString(titled, slot::kTitledTitle);
    }
    if (rt::Ref descriptor = ContentDescriptorOf(model)) {
        entry.catalogId = rt::ReadString(descriptor, slot::kDescriptorAdamId);
        entry.libraryId = LibrarySongOf(DescriptorIdentifier(descriptor));
    }
    // The same Artwork object as the now playing item's.
    if (rt::Ref artwork = QueueEntryArtwork(model)) {
        entry.artwork = ReadArtworkObject(artwork);
        entry.hasArtwork = true;
        artworkOut = std::move(artwork);
    }
    return entry;
}

// The sections of the queue: PlayQueueSection objects, each a container of entries (IComponentModelContainer).
std::vector<rt::Ref> QueueSections(std::string& failure) {
    rt::Ref queue = CurrentPlayQueue(failure);
    rt::Ref sections;
    // An IObservableVector<IComponentModel>.
    if (queue && (FAILED(rt::CallSlot(queue, slot::kPlayQueueSections, sections.Put())) || !sections)) {
        failure = "the queue has no sections";
    }
    if (!sections) return {};
    std::optional<std::vector<rt::Ref>> models = ComponentModels(sections, kMaxQueueEntries);
    if (!models) {
        failure = "the queue's sections are not an IVector<IComponentModel>: this version of Apple Music changed them";
    }
    return models.value_or(std::vector<rt::Ref>{});
}

// The entries of one section, with the section's kind.
std::vector<rt::Ref> SectionEntries(const rt::Ref& sectionModel, int32_t& kind) {
    rt::Ref section, container, items;
    kind = 0;
    if (rt::Query(sectionModel, rt::GuidOf(amp::kIidPlayQueueSection), section)) {
        rt::CallSlot(section, slot::kSectionKind, &kind);
    }
    if (!rt::Query(sectionModel, rt::GuidOf(amp::kIidComponentModelContainer), container) ||
        FAILED(rt::CallSlot(container, slot::kContainerItems, items.Put())) || !items) {
        return {};
    }
    // One past the cap, so that ReadAppleQueue sees a section longer than it reads.
    return ComponentModels(items, kMaxQueueEntries + 1).value_or(std::vector<rt::Ref>{});
}

// The covers of the entries last read, by PlayQueueItemID, so an image of a queue entry costs one lookup and not a
// walk of the queue. Never freed: Apple's objects must not be released while the process exits (see ~WinHost).
struct QueueArtworkIndex {
    std::mutex lock;
    std::unordered_map<uint64_t, rt::Ref> byId;
    unsigned long long builtAt = 0;  // GetTickCount64 of the last walk, 0 before any
};
constexpr unsigned long long kQueueArtworkRewalkMs = 1000;  // a missing id walks the queue again at most this often

QueueArtworkIndex& QueueArtworks() {
    static QueueArtworkIndex* index = new QueueArtworkIndex();
    return *index;
}

void StoreQueueArtworks(std::unordered_map<uint64_t, rt::Ref> byId, unsigned long long builtAt) {
    QueueArtworkIndex& index = QueueArtworks();
    std::lock_guard<std::mutex> guard(index.lock);
    index.byId.swap(byId);
    index.builtAt = builtAt;
}

// The entries of the queue, section by section, until kMaxQueueEntries of them counted: `visit(model, sectionKind)`
// says whether an entry counts. True when the queue holds more than were counted.
template <class Visit>
bool WalkQueue(const std::vector<rt::Ref>& sections, Visit&& visit) {
    size_t counted = 0;
    for (const rt::Ref& sectionModel : sections) {
        int32_t kind = 0;
        for (const rt::Ref& model : SectionEntries(sectionModel, kind)) {
            if (counted >= kMaxQueueEntries) return true;
            if (visit(model, kind)) ++counted;
        }
    }
    return false;
}

// The cover of each entry, by its id, without reading the rest of the entry.
std::unordered_map<uint64_t, rt::Ref> WalkQueueArtworks() {
    std::unordered_map<uint64_t, rt::Ref> byId;
    std::string failure;
    WalkQueue(QueueSections(failure), [&byId](const rt::Ref& model, int32_t) {
        rt::Ref item;
        uint64_t id = 0;
        if (rt::Query(model, rt::GuidOf(amp::kIidPlayQueueItem), item) &&
            SUCCEEDED(rt::CallSlot(item, slot::kQueueItemId, &id))) {
            if (rt::Ref artwork = QueueEntryArtwork(model)) byId.emplace(id, std::move(artwork));
        }
        return true;
    });
    return byId;
}

rt::VectorIids CollectionIids(const char* const (&iids)[4]) {
    return {rt::GuidOf(iids[0]), rt::GuidOf(iids[1]), rt::GuidOf(iids[2]), rt::GuidOf(iids[3])};
}

}  // namespace

std::optional<std::vector<AmpQueueEntry>> ReadAppleQueue(std::string& failure, bool& cut) {
    cut = false;
    std::vector<rt::Ref> sections = QueueSections(failure);
    if (!failure.empty()) return std::nullopt;
    std::vector<AmpQueueEntry> entries;
    std::unordered_map<uint64_t, rt::Ref> artworks;
    cut = WalkQueue(sections, [&](const rt::Ref& model, int32_t kind) {
        rt::Ref artwork;
        std::optional<AmpQueueEntry> entry = ReadQueueEntry(model, kind, artwork);
        if (!entry) return false;
        if (artwork) artworks.emplace(entry->id, std::move(artwork));
        entries.push_back(std::move(*entry));
        return true;
    });
    StoreQueueArtworks(std::move(artworks), GetTickCount64());
    return entries;
}

rt::Ref QueuedArtwork(uint64_t itemId) {
    QueueArtworkIndex& index = QueueArtworks();
    {
        std::lock_guard<std::mutex> guard(index.lock);
        if (auto found = index.byId.find(itemId); found != index.byId.end()) return found->second;
        if (index.builtAt != 0 && GetTickCount64() - index.builtAt < kQueueArtworkRewalkMs) return {};
    }
    std::unordered_map<uint64_t, rt::Ref> byId = WalkQueueArtworks();
    auto found = byId.find(itemId);
    rt::Ref artwork = found != byId.end() ? found->second : rt::Ref{};
    StoreQueueArtworks(std::move(byId), GetTickCount64());
    return artwork;
}

void ForgetQueuedArtworkForTests() { StoreQueueArtworks({}, 0); }

rt::Ref StartAppleQueueMove(uint64_t itemId, uint64_t anchorId, std::string& failure) {
    rt::Ref queue = CurrentPlayQueue(failure);
    if (!queue) return {};
    rt::Ref ids = rt::MakeVector(CollectionIids(amp::kIidsUInt64Collections), std::vector<uint64_t>{itemId});
    rt::Ref operation;
    HRESULT hr = rt::CallSlot(queue, slot::kPlayQueueMove, ids.Get(), anchorId, operation.Put());
    if (FAILED(hr) || !operation) {
        failure = "MovePlayQueueItemsAsync failed (code " + HresultText(hr) + ")";
        return {};
    }
    return operation;
}

rt::Ref StartAppleQueueRemove(uint64_t itemId, std::string& failure) {
    rt::Ref queue = CurrentPlayQueue(failure);
    if (!queue) return {};
    // DeletePlayQueueItemsAsync takes an IVector<UInt64> of entry ids and returns an IAsyncAction.
    rt::Ref ids = rt::MakeVector(CollectionIids(amp::kIidsUInt64Collections), std::vector<uint64_t>{itemId});
    rt::Ref operation;
    HRESULT hr = rt::CallSlot(queue, slot::kPlayQueueDelete, ids.Get(), operation.Put());
    if (FAILED(hr) || !operation) {
        failure = "DeletePlayQueueItemsAsync failed (code " + HresultText(hr) + ")";
        return {};
    }
    return operation;
}

std::string DescriptorIdentifier(const rt::Ref& descriptor) {
    return descriptor ? rt::ReadString(descriptor, slot::kDescriptorMakeIdentifier) : std::string();
}

namespace {

rt::Ref DescriptorStatics(std::string& failure) {
    rt::Ref statics;
    rt::Activation activation = rt::GetActivationFactory(L"AMP.Services.CommonModels.ContentDescriptor",
                                                         rt::GuidOf(amp::kIidContentDescriptorStatics), statics);
    if (FAILED(activation.result)) failure = "ContentDescriptor statics missing (code " + HresultText(activation.result) + ")";
    return statics;
}

rt::Ref CurrentPlayer(std::string& failure) {
    rt::Ref statics, current, player;
    rt::GetActivationFactory(L"AMP.Services.Player", kIidPlayerStatics, statics);
    if (!statics || FAILED(rt::CallSlot(statics, slot::kPlayerStaticsCurrent, current.Put())) || !current ||
        !rt::QueryLayout(current, amp::kPlayerLayouts, player)) {
        failure = "Apple's player is not reachable";
        return {};
    }
    return player;
}

}  // namespace

rt::Ref DescriptorFromJson(const std::string& json, std::string& failure) {
    rt::Ref statics = DescriptorStatics(failure);
    if (!statics) return {};
    rt::HString text(FromUtf8(json));
    rt::Ref list, first, typed;
    HRESULT hr = rt::CallSlot(statics, slot::kDescriptorsDeserialize, text.Get(), list.Put());
    UINT32 size = 0;
    if (SUCCEEDED(hr) && list) rt::CallSlot(list, rt::kVectorSizeSlot, &size);
    if (size == 0 || FAILED(rt::CallSlot(list, rt::kVectorGetAtSlot, 0u, first.Put())) || !first ||
        !rt::Query(first, rt::GuidOf(amp::kIidContentDescriptor), typed)) {
        failure = "Apple read no content descriptor from the JSON (code " + HresultText(hr) + ")";
        return {};
    }
    return typed;
}

std::string DescriptorsJson(const rt::Ref& descriptor, std::string& failure) {
    rt::Ref statics = DescriptorStatics(failure);
    if (!statics || !descriptor) return {};
    rt::Ref items = rt::MakeVector(CollectionIids(amp::kIidsContentDescriptorCollections), std::vector<rt::Ref>{descriptor});
    HSTRING text = nullptr;
    HRESULT hr = rt::CallSlot(statics, slot::kDescriptorsSerialize, items.Get(), &text);
    std::string json = SUCCEEDED(hr) ? rt::TakeString(text) : std::string();
    if (json.empty()) failure = "Apple wrote no JSON for the content descriptor (code " + HresultText(hr) + ")";
    return json;
}

namespace {

rt::Ref LibraryPlayback(int action, const rt::Ref& container, const rt::Ref& start, bool shuffle, std::string& failure) {
    rt::Ref factory, created, args, operation;
    rt::GetActivationFactory(L"AMP.Services.StartOrQueuePlaybackArgs", rt::GuidOf(amp::kIidActivationFactory), factory);
    if (!factory || FAILED(rt::CallSlot(factory, slot::kActivateInstance, created.Put())) || !created ||
        !rt::Query(created, rt::GuidOf(amp::kIidStartOrQueuePlaybackArgs), args)) {
        failure = "StartOrQueuePlaybackArgs cannot be made";
        return {};
    }
    rt::Ref items = rt::MakeVector(CollectionIids(amp::kIidsContentDescriptorCollections), std::vector<rt::Ref>{container});
    HRESULT hr = rt::CallSlot(args, slot::kStartArgsPutAction, action);
    if (SUCCEEDED(hr)) hr = rt::CallSlot(args, slot::kStartArgsPutItems, items.Get());
    if (SUCCEEDED(hr) && start) hr = rt::CallSlot(args, slot::kStartArgsPutStartItem, start.Get());
    if (SUCCEEDED(hr)) {
        hr = rt::CallSlot(args, slot::kStartArgsPutShuffleMode, shuffle ? amp::kShuffleTracks : amp::kShuffleOff);
    }
    if (FAILED(hr)) {
        failure = "the playback arguments refused a value (code " + HresultText(hr) + ")";
        return {};
    }
    rt::Ref player = CurrentPlayer(failure);
    if (!player) return {};
    hr = rt::CallSlot(player, slot::kPlayerStartOrQueueLibraryPlayback, args.Get(), operation.Put());
    if (FAILED(hr) || !operation) {
        failure = "StartOrQueueLibraryPlaybackAsync failed (code " + HresultText(hr) + ")";
        return {};
    }
    return operation;
}

}  // namespace

rt::Ref StartLibraryPlayback(const rt::Ref& container, const rt::Ref& start, bool shuffle, std::string& failure) {
    return LibraryPlayback(amp::kPlayOrQueueStartPlayback, container, start, shuffle, failure);
}

rt::Ref QueueLibrarySong(const rt::Ref& song, bool next, std::string& failure) {
    return LibraryPlayback(next ? amp::kPlayOrQueueQueueNext : amp::kPlayOrQueueQueueLater, song, {}, false, failure);
}

}  // namespace ampify::win
