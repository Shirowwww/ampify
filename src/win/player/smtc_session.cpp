#include "smtc_session.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>

#include "../../core/base/text_util.hpp"
#include "../system/win_common.hpp"

namespace ampify::win {

namespace {

// Windows.Media.Control, from windows.media.control.h.
const GUID kIidManagerStatics = rt::GuidOf("2050C4EE-11A0-57DE-AED7-C97C70338245");
const GUID kIidSession = rt::GuidOf("7148C835-9B14-5AE2-AB85-DC9B1C14E1A8");
const GUID kIidPlaybackInfo = rt::GuidOf("94B4B6CF-E8BA-51AD-87A7-C10ADE106127");
// TypedEventHandler<GlobalSystemMediaTransportControlsSession, PlaybackInfoChangedEventArgs> and the timeline's.
const GUID kIidPlaybackChangedHandler = rt::GuidOf("2BDF1426-D41F-5896-897F-EFC0B0FA7392");
const GUID kIidTimelineChangedHandler = rt::GuidOf("E8BF62AF-FAC1-5FFF-9053-0BF191AE777E");
const GUID kIidAgileObject = rt::GuidOf("94EA2B94-E9CC-49E0-C0FF-EE64CA8F5B90");
const GUID kIidTimeline = rt::GuidOf("EDE34136-6F25-588D-8ECF-EA5B6735AAA5");
const GUID kIidMediaProperties = rt::GuidOf("68856CF6-ADB4-54B2-AC16-05837907ACB6");

constexpr int kStaticsRequestAsync = 6;
constexpr int kManagerGetSessions = 7;
constexpr int kVectorViewGetAt = 6;
constexpr int kVectorViewSize = 7;
constexpr int kSessionAppId = 6;
constexpr int kSessionMediaPropertiesAsync = 7;
constexpr int kSessionTimeline = 8;
constexpr int kSessionPlaybackInfo = 9;
constexpr int kSessionPlay = 10;
constexpr int kSessionPause = 11;
constexpr int kSessionSkipNext = 16;
constexpr int kSessionSkipPrevious = 17;
constexpr int kSessionChangePosition = 24;
constexpr int kSessionAddTimelineChanged = 25;
constexpr int kSessionRemoveTimelineChanged = 26;
constexpr int kSessionAddPlaybackChanged = 27;
constexpr int kSessionRemovePlaybackChanged = 28;
constexpr int kInfoStatus = 7;
constexpr int kTimelineStart = 6;
constexpr int kTimelineEnd = 7;
constexpr int kTimelinePosition = 10;
constexpr int kTimelineLastUpdated = 11;
constexpr int kPropertiesTitle = 6;
constexpr int kPropertiesArtist = 9;
constexpr int kPropertiesAlbum = 10;
constexpr int kPropertiesThumbnail = 15;

// Windows.Storage.Streams, from windows.storage.streams.h.
const GUID kIidStreamReference = rt::GuidOf("33EE3134-1DD6-4E3A-8067-D1C162E8642B");
const GUID kIidContentTypeProvider = rt::GuidOf("97D098A5-3B99-4DE9-88A5-E11D2F50C795");
const GUID kIidRandomAccessStream = rt::GuidOf("905A0FE1-BC53-11DF-8C49-001E4FC686DA");
constexpr int kReferenceOpenRead = 6;
constexpr int kContentType = 6;
constexpr size_t kMaxThumbnailBytes = 4 * 1024 * 1024;  // what Ampify.player.artwork() hands a script

constexpr unsigned long long kPropertiesEveryMs = 1000;
constexpr DWORD kCommandTimeoutMs = 3000;

// The session id of Apple Music contains "AppleMusic" (its package family is AppleInc.AppleMusicWin_...).
bool IsAppleMusic(const std::string& appId) {
    std::string lower = ToLowerAscii(appId);
    return lower.find("applemusic") != std::string::npos;
}

// The Apple Music session among the manager's sessions. False when there is none.
bool FindAppleMusicSession(const rt::Ref& manager, rt::Ref& found, std::string& foundAppId) {
    rt::Ref sessions;
    if (FAILED(rt::CallSlot(manager, kManagerGetSessions, sessions.Put())) || !sessions) return false;
    uint32_t count = 0;
    rt::CallSlot(sessions, kVectorViewSize, &count);
    for (uint32_t i = 0; i < count; ++i) {
        rt::Ref candidate, session;
        if (FAILED(rt::CallSlot(sessions, kVectorViewGetAt, i, candidate.Put())) ||
            !rt::Query(candidate, kIidSession, session)) {
            continue;
        }
        std::string appId = rt::ReadString(session, kSessionAppId);
        if (IsAppleMusic(appId)) {
            found = session;
            foundAppId = appId;
            return true;
        }
    }
    return false;
}

// Whether both are the same object: Windows gives one per session, and a new one to a session that came back.
bool Same(const rt::Ref& one, const rt::Ref& other) {
    rt::Ref first, second;
    return rt::Query(one, __uuidof(IUnknown), first) && rt::Query(other, __uuidof(IUnknown), second) &&
           first.Get() == second.Get();
}

// Starts the asynchronous call at `slot` of `object`, waits for it and gives its result.
bool AwaitResult(const rt::Ref& object, int slot, DWORD timeoutMs, rt::Ref& result) {
    rt::Ref operation;
    return SUCCEEDED(rt::CallSlot(object, slot, operation.Put())) && operation && rt::Wait(operation, timeoutMs) &&
           SUCCEEDED(rt::CallSlot(operation, rt::kAsyncGetResultsSlot, result.Put())) && result;
}

// The last state and position Windows gave, each written by its event or by the first read.
struct Latest {
    std::mutex lock;
    std::optional<int32_t> status;
    std::optional<SmtcReading> timeline;  // its four times only
};

std::optional<int32_t> ReadStatus(void* session) {
    rt::Ref object, info;
    int32_t status = 0;
    if (FAILED(rt::CallSlot(session, kSessionPlaybackInfo, object.Put())) ||
        !rt::Query(object, kIidPlaybackInfo, info) || FAILED(rt::CallSlot(info, kInfoStatus, &status))) {
        return std::nullopt;
    }
    return status;
}

std::optional<SmtcReading> ReadTimeline(void* session) {
    rt::Ref object, timeline;
    if (FAILED(rt::CallSlot(session, kSessionTimeline, object.Put())) || !rt::Query(object, kIidTimeline, timeline)) {
        return std::nullopt;
    }
    SmtcReading reading;
    rt::CallSlot(timeline, kTimelineStart, &reading.startTicks);  // TimeSpan: 100 ns
    rt::CallSlot(timeline, kTimelineEnd, &reading.endTicks);
    rt::CallSlot(timeline, kTimelinePosition, &reading.positionTicks);
    rt::CallSlot(timeline, kTimelineLastUpdated, &reading.lastUpdated);  // DateTime: 100 ns since 1601
    return reading;
}

// Handler of one of the session's events: reads what changed from the session that raised it. Agile.
class ChangeReader final : public IUnknown {
public:
    ChangeReader(const GUID& iid, std::shared_ptr<Latest> latest) : m_iid(iid), m_latest(std::move(latest)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!IsEqualGUID(iid, __uuidof(IUnknown)) && !IsEqualGUID(iid, kIidAgileObject) && !IsEqualGUID(iid, m_iid)) {
            return E_NOINTERFACE;
        }
        AddRef();
        *out = this;
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --m_refs;
        if (left == 0) delete this;
        return left;
    }
    virtual HRESULT STDMETHODCALLTYPE Invoke(void* session, void*) {
        if (IsEqualGUID(m_iid, kIidPlaybackChangedHandler)) {
            const std::optional<int32_t> status = ReadStatus(session);
            std::lock_guard lock(m_latest->lock);
            if (status) m_latest->status = status;
        } else {
            const std::optional<SmtcReading> timeline = ReadTimeline(session);
            std::lock_guard lock(m_latest->lock);
            if (timeline) m_latest->timeline = timeline;
        }
        return S_OK;
    }

private:
    ~ChangeReader() = default;
    std::atomic<ULONG> m_refs{1};
    GUID m_iid;
    std::shared_ptr<Latest> m_latest;
};

int64_t NowFileTime() {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return static_cast<int64_t>((static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime);
}

}  // namespace

// Follows a session's state and position. GetPlaybackInfo and GetTimelineProperties hand out an object that Windows
// replaces from a worker thread without a lock: polled, they now and then gave one already freed, and Apple Music
// crashed. Windows raises a session's events one at a time, right after the replacement, so a read there is safe.
class SmtcWatch {
public:
    explicit SmtcWatch(rt::Ref session) : m_session(std::move(session)) {
        m_playback = Add(kSessionAddPlaybackChanged, kIidPlaybackChangedHandler);
        m_timeline = Add(kSessionAddTimelineChanged, kIidTimelineChangedHandler);
        if (!Follows()) return;
        // What holds until the first change, read once; an event that came meanwhile is newer.
        const std::optional<int32_t> status = ReadStatus(m_session.Get());
        const std::optional<SmtcReading> timeline = ReadTimeline(m_session.Get());
        std::lock_guard lock(m_latest->lock);
        if (!m_latest->status) m_latest->status = status;
        if (!m_latest->timeline) m_latest->timeline = timeline;
    }
    ~SmtcWatch() {
        if (m_playback) rt::CallSlot(m_session, kSessionRemovePlaybackChanged, *m_playback);
        if (m_timeline) rt::CallSlot(m_session, kSessionRemoveTimelineChanged, *m_timeline);
    }
    SmtcWatch(const SmtcWatch&) = delete;
    SmtcWatch& operator=(const SmtcWatch&) = delete;

    // False when Windows refused an event: the values would never change.
    bool Follows() const { return m_playback && m_timeline; }

    SmtcReading Get() const {
        std::lock_guard lock(m_latest->lock);
        SmtcReading reading = m_latest->timeline.value_or(SmtcReading{});
        reading.status = m_latest->status.value_or(0);
        return reading;
    }

private:
    std::optional<int64_t> Add(int slot, const GUID& iid) {
        rt::Ref handler(new ChangeReader(iid, m_latest));
        int64_t token = 0;  // EventRegistrationToken
        if (FAILED(rt::CallSlot(m_session, slot, handler.Get(), &token))) return std::nullopt;
        return token;
    }

    rt::Ref m_session;
    std::shared_ptr<Latest> m_latest = std::make_shared<Latest>();
    std::optional<int64_t> m_playback, m_timeline;
};

SmtcSession::SmtcSession(unsigned long long searchEveryMs) : m_searchEveryMs(searchEveryMs) {}
SmtcSession::~SmtcSession() = default;

bool SmtcSession::Start(std::string& failure) {
    if (m_started) return true;
    rt::Ref statics;
    rt::Activation activation = rt::GetActivationFactory(
        L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager", kIidManagerStatics, statics);
    if (FAILED(activation.result) || FAILED(rt::CallSlot(statics, kStaticsRequestAsync, m_request.Put())) ||
        !m_request) {
        failure = "SMTC API not available on this Windows";
        return false;
    }
    m_started = true;
    return true;
}

void SmtcSession::FindSession() {
    m_searchedAt = GetTickCount64();
    rt::Ref found;
    std::string appId;
    const bool there = FindAppleMusicSession(m_manager, found, appId);
    if (there && m_session && Same(found, m_session)) return;
    // A session that is gone keeps its last state for ever, and raises no event any more.
    m_watch.reset();
    m_session.Reset();
    m_properties.Reset();
    m_propertiesAt = 0;
    m_title.clear();
    m_artist.clear();
    m_album.clear();
    if (!there) return;
    m_session = found;
    m_appId = appId;
    m_watch = std::make_unique<SmtcWatch>(m_session);
    if (m_watch->Follows()) return;
    m_watch.reset();
    m_session.Reset();  // looked for again
}

std::optional<SmtcReading> SmtcSession::Read() {
    if (!m_started) return std::nullopt;
    if (!m_manager) {
        if (rt::StateOf(m_request) == rt::AsyncState::Running) return std::nullopt;
        if (rt::StateOf(m_request) == rt::AsyncState::Failed ||
            FAILED(rt::CallSlot(m_request, rt::kAsyncGetResultsSlot, m_manager.Put())) || !m_manager) {
            m_started = false;  // a later Start() asks again
            m_request.Reset();
            return std::nullopt;
        }
        m_request.Reset();
    }
    unsigned long long now = GetTickCount64();
    if (now - m_searchedAt >= m_searchEveryMs) FindSession();
    if (!m_session) return std::nullopt;

    SmtcReading reading = m_watch->Get();
    reading.now = NowFileTime();

    // The titles come from an asynchronous call: collected when done, asked again every second.
    if (m_properties && rt::StateOf(m_properties) != rt::AsyncState::Running) {
        rt::Ref propertiesObject, properties;
        if (rt::StateOf(m_properties) == rt::AsyncState::Completed &&
            SUCCEEDED(rt::CallSlot(m_properties, rt::kAsyncGetResultsSlot, propertiesObject.Put())) &&
            rt::Query(propertiesObject, kIidMediaProperties, properties)) {
            m_title = rt::ReadString(properties, kPropertiesTitle);
            m_artist = rt::ReadString(properties, kPropertiesArtist);
            m_album = rt::ReadString(properties, kPropertiesAlbum);
        }
        m_properties.Reset();
    }
    if (!m_properties && now - m_propertiesAt >= kPropertiesEveryMs) {
        m_propertiesAt = now;
        rt::CallSlot(m_session, kSessionMediaPropertiesAsync, m_properties.Put());
    }
    reading.title = m_title;
    reading.artist = m_artist;
    reading.album = m_album;
    return reading;
}

bool SmtcSession::Command(PlayerCommand command, int64_t seekMs) {
    if (!m_session) return false;
    rt::Ref operation;
    HRESULT hr = E_FAIL;
    switch (command) {
        case PlayerCommand::Play: hr = rt::CallSlot(m_session, kSessionPlay, operation.Put()); break;
        case PlayerCommand::Pause: hr = rt::CallSlot(m_session, kSessionPause, operation.Put()); break;
        case PlayerCommand::Next: hr = rt::CallSlot(m_session, kSessionSkipNext, operation.Put()); break;
        case PlayerCommand::Previous: hr = rt::CallSlot(m_session, kSessionSkipPrevious, operation.Put()); break;
        case PlayerCommand::Seek: {
            // The position is a TimeSpan from the start of the timeline, in 100 ns.
            const int64_t start = m_watch->Get().startTicks;
            hr = rt::CallSlot(m_session, kSessionChangePosition, start + MsToTicks(seekMs), operation.Put());
            break;
        }
    }
    if (FAILED(hr) || !operation || !rt::Wait(operation, kCommandTimeoutMs)) return false;
    // IAsyncOperation<Boolean>.GetResults: whether the app accepted the command.
    unsigned char accepted = 0;
    return SUCCEEDED(rt::CallSlot(operation, rt::kAsyncGetResultsSlot, &accepted)) && accepted != 0;
}

std::optional<ArtworkHost::File> ReadSmtcThumbnail(DWORD timeoutMs) {
    rt::EnsureMultithreaded();
    rt::Ref statics, manager, session, propertiesObject, properties, thumbnailObject, thumbnail, stream;
    std::string appId;
    if (FAILED(rt::GetActivationFactory(L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager",
                                        kIidManagerStatics, statics)
                   .result) ||
        !AwaitResult(statics, kStaticsRequestAsync, timeoutMs, manager) ||
        !FindAppleMusicSession(manager, session, appId) ||
        !AwaitResult(session, kSessionMediaPropertiesAsync, timeoutMs, propertiesObject) ||
        !rt::Query(propertiesObject, kIidMediaProperties, properties) ||
        FAILED(rt::CallSlot(properties, kPropertiesThumbnail, thumbnailObject.Put())) || !thumbnailObject ||
        !rt::Query(thumbnailObject, kIidStreamReference, thumbnail) ||
        !AwaitResult(thumbnail, kReferenceOpenRead, timeoutMs, stream)) {
        return std::nullopt;
    }
    ArtworkHost::File file;
    rt::Ref typed, randomAccess;
    // Windows may list several names ("image/jpeg,image/jpe,image/jpg"): the first is the type.
    if (rt::Query(stream, kIidContentTypeProvider, typed)) file.contentType = rt::ReadString(typed, kContentType);
    file.contentType = file.contentType.substr(0, file.contentType.find(','));
    if (file.contentType.empty()) file.contentType = "image/jpeg";

    // shcore's bridge turns the WinRT stream into a plain IStream, read synchronously on this worker thread.
    using CreateStream = HRESULT(WINAPI*)(IUnknown*, REFIID, void**);
    static const HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create = shcore ? reinterpret_cast<CreateStream>(GetProcAddress(shcore, "CreateStreamOverRandomAccessStream"))
                         : nullptr;
    IStream* plain = nullptr;
    if (!create || !rt::Query(stream, kIidRandomAccessStream, randomAccess) ||
        FAILED(create(static_cast<IUnknown*>(randomAccess.Get()), IID_IStream, reinterpret_cast<void**>(&plain)))) {
        return std::nullopt;
    }
    char chunk[64 * 1024];
    ULONG read = 0;
    while (SUCCEEDED(plain->Read(chunk, sizeof chunk, &read)) && read > 0 && file.bytes.size() <= kMaxThumbnailBytes) {
        file.bytes.append(chunk, read);
    }
    plain->Release();
    if (file.bytes.empty() || file.bytes.size() > kMaxThumbnailBytes) return std::nullopt;
    return file;
}

}  // namespace ampify::win
