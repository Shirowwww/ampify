#pragma once

// The Apple Music session of the Windows media controls (Windows.Media.Control,
// GlobalSystemMediaTransportControlsSessionManager): a public, documented API, used when Apple's player object is not
// reachable (AMPLibraryAgent.exe, a new Apple Music version, a refusal). It reads the state, the title, artist and
// album, the position and the length, and sends play, pause, next, previous and seek, as the volume flyout of Windows
// does. It never changes the volume.
//
// Vtable slots and interface identifiers: Windows SDK, windows.media.control.h (the same values as the windows-rs
// bindings, crates/libs/windows/src/Windows/Media/Control/mod.rs). Every call runs on the JavaScript thread and never
// blocks it for long: the asynchronous reads are started on one poll and collected on a later one. The state and the
// position are the exception: they are read as Windows announces them, on its thread (SmtcWatch).

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "../../core/extensions/host.hpp"
#include "../../core/extensions/image_host.hpp"
#include "../../core/player/player_model.hpp"
#include "../xaml/winrt_abi.hpp"

namespace ampify::win {

class SmtcWatch;

class SmtcSession {
public:
    explicit SmtcSession(unsigned long long searchEveryMs = 2000);
    ~SmtcSession();
    SmtcSession(const SmtcSession&) = delete;
    SmtcSession& operator=(const SmtcSession&) = delete;

    // Starts the request for the session manager. False when the API is missing (Windows before 10 1809).
    bool Start(std::string& failure);
    bool Started() const { return m_started; }
    // True while the Apple Music session is there.
    bool Found() const { return static_cast<bool>(m_session); }
    const std::string& AppId() const { return m_appId; }

    // Advances the pending operations, looks every `searchEveryMs` for a session that came, went or was replaced, and
    // reads the state. nullopt while there is no Apple Music session.
    std::optional<SmtcReading> Read();

    // TryPlayAsync, TryPauseAsync, TrySkipNextAsync, TrySkipPreviousAsync, TryChangePlaybackPositionAsync. True when
    // Apple Music accepted the command within 3 s.
    bool Command(PlayerCommand command, int64_t seekMs);

private:
    void FindSession();

    const unsigned long long m_searchEveryMs;
    bool m_started = false;
    rt::Ref m_request;  // IAsyncOperation<GlobalSystemMediaTransportControlsSessionManager>
    rt::Ref m_manager;
    rt::Ref m_session;
    std::unique_ptr<SmtcWatch> m_watch;  // set with m_session
    std::string m_appId;
    unsigned long long m_searchedAt = 0;

    rt::Ref m_properties;  // IAsyncOperation<...MediaProperties>, pending
    unsigned long long m_propertiesAt = 0;
    std::string m_title, m_artist, m_album;
};

// The thumbnail of Apple Music's media session, the cover Windows shows in its media flyout, files of one's own
// included. Blocking, up to about `timeoutMs` per step: call it from a worker thread. nullopt without a session or
// a thumbnail.
std::optional<ArtworkHost::File> ReadSmtcThumbnail(DWORD timeoutMs);

}  // namespace ampify::win
