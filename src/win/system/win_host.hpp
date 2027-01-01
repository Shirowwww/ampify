#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include "../../core/extensions/app_info.hpp"
#include "../../core/extensions/file_cache.hpp"
#include "../../core/extensions/host.hpp"
#include "../../core/extensions/image_host.hpp"
#include "../../core/base/journal.hpp"
#include "../../core/natives/clipboard.hpp"
#include "../../core/natives/fs.hpp"
#include "../../core/natives/http.hpp"
#include "../../core/natives/keyboard.hpp"
#include "../../core/player/player_modes.hpp"
#include "../../core/base/settings.hpp"

namespace ampify {

// The kernel's Host on Windows. Settings live in settings.txt and each element's storage in
// storage\<id>.json, both under the data folder. Shortcuts are registered on the thread that runs the
// JavaScript, and Service() on that same thread receives their presses. HTTPS goes through WinHTTP.
// The elements' audio gain reaches the samples in AMPLibraryAgent.exe only. Nothing here throws, because an exception
// cannot cross the C frames of QuickJS. The Ampify services (Discord, icon, remote control, MIDI, output files) are
// capabilities kept in src/win/system/win_services.*.
namespace win {
class PlayerBridge;
class Services;
class KitCommandRunner;
class SpotifyControl;
class PictureService;

// One HTTPS request through WinHTTP, from any thread. WinHost's requests go through it, and so does what the kernel
// asks on its own where no element does (Sing's voice gate, src/win/audio/sing.cpp).
HttpResponse SendHttps(const wchar_t* verb, const std::string& url, const std::string& body, const HttpHeaders& headers);

// The next bytes of an answer, up to `size`, into `buffer`; `read` is 0 at its end. False when the connection failed.
using ReadPiece = std::function<bool(char* buffer, unsigned long size, unsigned long& read)>;

// The answer `read` gives, 8 MB at most. One that stops before the length its server announced (`announced`), or that
// takes too long, has status 0: half a file never passes for a whole one.
HttpResponse ReadAnswer(int status, std::optional<size_t> announced, const ReadPiece& read);
}

class WinHost : public Host, public HttpPostHost, public BrowserHost, public ImageHost, public ArtworkHost,
                public LoopHost, public PlayerModesHost, public PlayerVolumeHost, public PlayerRateHost, public KeyUnbindHost,
                public ClipboardHost, public OpenFileHost, public AppInfoHost, public CacheHost {
public:
    using KeyCallback = std::function<void(const std::string& elementId, const std::string& combo)>;
    using EventSink = std::function<void(const std::string& entry, const std::string& payload)>;

    WinHost(std::string process, std::filesystem::path kitDirectory, Settings& settings, Journal& journal);
    ~WinHost() override;

    WinHost(const WinHost&) = delete;
    WinHost& operator=(const WinHost&) = delete;

    // Call it on the JavaScript thread, regularly. Delivers the shortcut presses queued for this thread, and
    // removes the notification icon once its balloon has been shown.
    void Service(const KeyCallback& onKey);

    // Where the services send the events of the elements (tray clicks, MIDI): ExtensionLoader::DeliverEvent.
    void SetEventSink(EventSink sink);

    std::string Process() const override;
    std::string Locale() const override;
    std::string Region() const override;

    std::optional<std::string> ReadSetting(const std::string& key) override;
    void WriteSetting(const std::string& key, const std::string& value) override;

    std::optional<std::string> ReadStorage(const std::string& elementId) override;
    bool WriteStorage(const std::string& elementId, const std::string& json) override;

    // Ampify.cache: cache\<id>\, one file per key.
    std::optional<std::string> ReadCache(const std::string& elementId, const std::string& key) override;
    bool WriteCache(const std::string& elementId, const std::string& key, const std::string& json) override;
    void RemoveCache(const std::string& elementId, const std::string& key) override;

    PlayerSnapshot Player() override;
    bool Control(PlayerCommand command, int64_t seekMs) override;
    // Hands `snapshot` to the interface thread's now-playing feed (src/core/player/now_playing.hpp).
    void PublishNowPlaying(const PlayerSnapshot& snapshot);

    bool SetGainDb(const std::string& elementId, double db) override;

    void Notify(const std::string& elementId, const std::string& title, const std::string& text) override;

    bool RegisterKey(const std::string& elementId, const std::string& combo) override;
    void UnregisterKeys(const std::string& elementId) override;
    bool UnregisterKey(const std::string& elementId, const std::string& combo) override;
    bool CopyText(const std::string& text) override;
    std::string AppVersion() override;
    std::string ActiveTheme() override;
    std::optional<std::string> PasteText() override;
    std::optional<OpenFileHost::File> OpenFile(const OpenFileHost::Options& options, std::string* error) override;

    HttpResponse HttpGet(const std::string& url) override;
    HttpResponse HttpPost(const std::string& url, const std::string& body, const HttpHeaders& headers) override;
    HttpResponse HttpGetWithHeaders(const std::string& url, const HttpHeaders& headers) override;
    HttpResponse HttpSend(const std::string& method, const std::string& url, const std::string& body,
                          const HttpHeaders& headers) override;
    bool OpenInBrowser(const std::string& url) override;
    std::optional<RgbaImage> DecodeImage(const std::string& bytes, uint32_t maxSide) override;
    std::optional<ArtworkHost::File> CurrentArtwork() override;
    std::optional<std::string> LoopFromVideo(const std::string& video, const LoopHost::Options& options,
                                            std::string* error) override;

    UiModel& Ui() override { return m_ui; }

    // Apple's shuffle and repeat buttons ("ui" process) and the player volume ("ui": Apple's slider, "engine": the player
    // itself): src/core/player/player_modes.hpp.
    PlayerModes Modes() override;
    bool SetShuffle(bool on) override;
    bool SetRepeat(const std::string& mode) override;
    bool SetVolume(double volume) override;
    bool SetRate(double rate) override;
    double Rate() override;
    bool SetPreservesPitch(bool preserves) override;
    bool PreservesPitch() override;

    // AudioHost (src/core/audio/audio_host.hpp): in full in AMPLibraryAgent.exe, where the audio is rendered, read
    // only in the interface process. QueueHost (src/core/player/player_queue.hpp) in both processes.
    void* QueryCapability(std::string_view name) override;

private:
    struct Hotkey {
        int id;
        std::string elementId;
        std::string combo;
    };

    HttpResponse Send(const wchar_t* verb, const std::string& url, const std::string& body, const HttpHeaders& headers);

    UiModel m_ui;
    std::string m_process;
    std::filesystem::path m_kit;
    Settings& m_settings;
    Journal& m_journal;

    std::set<std::string> m_storageUnread;  // elements whose file exists but could not be read: it is not written over
    std::set<std::string> m_storageUnwritten;  // elements whose last write failed, already in the log
    std::map<int, Hotkey> m_hotkeys;
    int m_nextHotkeyId = 1;
    bool m_shortcutsHeld = false;  // given back to Windows for now (shortcut_hold.hpp)
    void FollowShortcutHold();

    // The message-only window of the JavaScript thread, made on first use; null when Windows refused it.
    void* MessageWindow();
    void* m_notifyWindow = nullptr;  // a message-only window that owns the notification icon and the copied text
    bool m_iconVisible = false;
    std::chrono::steady_clock::time_point m_balloonUntil;

    std::unique_ptr<win::PlayerBridge> m_player;  // Ampify.player and the queue capability, see src/win/player/player_bridge.*
    std::unique_ptr<win::Services> m_services;
    std::unique_ptr<win::KitCommandRunner> m_kitCommands;  // Ampify.kit.run, in AppleMusic.exe only
    std::unique_ptr<win::SpotifyControl> m_spotify;        // Ampify.spotify, in AppleMusic.exe only
    std::unique_ptr<win::PictureService> m_pictures;       // Ampify.picture
};

// Opens a music: link (music://music.apple.com/...) in Apple Music, through the ProgId its package gives the scheme.
// Any thread. False when Windows could not open it.
bool OpenInAppleMusic(const std::string& url);

}  // namespace ampify
