#pragma once

// The kit services of the Windows host, offered to the API modules as host capabilities: Discord Rich Presence,
// the notification area icon, the local remote control, MIDI input, the output files and the place of the library
// file. The first four are off until their setting is on (discord.enabled, tray.enabled, remote.enabled, midi.enabled;
// all 0 by default), and each element still needs its permission (checked by src/core/natives).
//
// Processes: the icon lives in AppleMusic.exe ("ui"); the remote control and MIDI in AMPLibraryAgent.exe
// ("engine"), where the player state and the internal gain are; Discord, the output files and the library in both.
//
// Threads: every capability method and Service() run on the JavaScript thread, as Host methods do. The service
// threads (icon, server, winmm, Discord) never call the host: they queue, and Service() acts.

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "../../core/extensions/host.hpp"
#include "../../core/base/i18n.hpp"
#include "../../core/base/journal.hpp"
#include "../../core/integrations/midi_map.hpp"
#include "../../core/natives/discord.hpp"
#include "../../core/natives/fs.hpp"
#include "../../core/natives/library.hpp"
#include "../../core/natives/midi.hpp"
#include "../../core/natives/remote.hpp"
#include "../../core/natives/tray.hpp"
#include "../../core/integrations/remote_protocol.hpp"
#include "../../core/library/playlist_writer.hpp"

namespace ampify::win {

class DiscordIpc;
class TrayIcon;
class RemoteServer;
class MidiInput;
class AirPlayService;

class Services final : public DiscordHost,
                       public TrayHost,
                       public MidiHost,
                       public RemoteHost,
                       public OutputFilesHost,
                       public LibraryHost,
                       public PlaylistHost,
                       private remote::Backend {
public:
    // Payloads for the elements: ExtensionLoader::DeliverEvent(entry, payload) in the kernel.
    using EventSink = std::function<void(const std::string& entry, const std::string& payload)>;

    // `host` gives the settings, the player and the gain. It is only called on the JavaScript thread, and not
    // before the first capability call or Service().
    Services(Host& host, std::string process, std::filesystem::path kit, Journal& journal);
    ~Services() override;

    Services(const Services&) = delete;
    Services& operator=(const Services&) = delete;

    void SetEventSink(EventSink sink);

    // The capability `name` (see Host::QueryCapability), or nullptr.
    void* Query(std::string_view name);

    // JavaScript thread, regularly: starts the services on first use, then runs what their threads queued.
    void Service();

    bool SetActivity(const std::string& elementId, const std::string& clientId,
                     const discord::Activity& activity) override;
    void ClearActivity(const std::string& elementId) override;
    bool SetTrayMenu(const std::string& elementId, const std::vector<TrayItem>& items) override;
    void RemoveTrayMenu(const std::string& elementId) override;
    bool SubscribeMidi(const std::string& elementId) override;
    void UnsubscribeMidi(const std::string& elementId) override;
    std::vector<std::string> MidiDevices() override;
    bool PublishRemoteState(const std::string& elementId, const std::string& json) override;
    void RemoveRemoteState(const std::string& elementId) override;
    bool WriteOutputText(const std::string& elementId, const std::string& name, const std::string& text,
                         std::string* error) override;
    std::filesystem::path LibraryFile() override;
    std::filesystem::path ArtworkFile(uint64_t persistentId) override;
    std::string AskEngine(const std::string& command, std::string& failure) override;
    std::filesystem::path PlaylistOwnersFile() override;

    // For the tests: what a device, the icon or a remote client would send.
    void InjectMidi(uint32_t packed);
    void InjectTrayCommand(unsigned command);
    uint16_t remotePort() const;
    bool trayRunning() const;
    bool midiOpen() const;

    // Commands of the kit's own items in the icon menu.
    static constexpr unsigned kTrayPrevious = 1;
    static constexpr unsigned kTrayNext = 2;
    static constexpr unsigned kTrayOpenKit = 3;
    static constexpr unsigned kTrayMiniPlayer = 4;  // opens Apple's mini player, or closes it when it is on screen
    static constexpr unsigned kTrayFirstElementItem = 100;

private:
    // remote::Backend, called on the server thread.
    std::string StatusJson() override;
    bool Command(remote::Action action) override;
    std::optional<double> SetGainDb(double db) override;

    struct RemoteTask {
        std::optional<remote::Action> action;  // empty: set the gain to `db`
        double db = 0;
        std::promise<std::optional<double>> done;
    };

    void EnsureStarted();
    void StartTray();
    void StartRemote();
    void StartMidi();
    void RebuildTrayMenu();
    void RefreshStatus();
    void Emit(const std::string& entry, const std::string& payload);
    std::optional<double> Queue(std::optional<remote::Action> action, double db);

    Host& m_host;
    std::string m_process;
    std::filesystem::path m_kit;
    Journal& m_journal;
    bool m_started = false;
    EventSink m_sink;

    std::unique_ptr<DiscordIpc> m_discord;
    std::string m_discordOwner;

    std::unique_ptr<TrayIcon> m_tray;
    std::map<std::string, std::vector<TrayItem>> m_trayItems;              // element id -> items
    std::map<unsigned, std::pair<std::string, int>> m_trayTargets;         // command -> (element id, item id)

    std::unique_ptr<RemoteServer> m_remote;
    bool m_remoteWaits = false;  // it could not start yet
    std::map<std::string, std::string> m_remoteStates;  // element id -> JSON object
    double m_remoteGainDb = 0;
    int m_ticks = 0;

    std::unique_ptr<AirPlayService> m_airplay;  // Ampify.airplay, in both processes, idle until an element calls it

    std::unique_ptr<MidiInput> m_midi;
    midi::Map m_midiMap;
    std::vector<std::string> m_midiSubscribers;

    // Filled by the service threads, emptied by Service().
    std::mutex m_queueMutex;
    std::vector<uint32_t> m_midiQueue;
    std::vector<unsigned> m_trayQueue;
    std::deque<std::shared_ptr<RemoteTask>> m_remoteQueue;
    std::string m_status = "{}";
};

}  // namespace ampify::win
