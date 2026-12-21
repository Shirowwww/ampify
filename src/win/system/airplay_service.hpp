#pragma once

// Ampify.airplay on Windows: DNS-SD discovery of `_airplay._tcp` (DnsServiceBrowse, DnsServiceResolve), and one worker
// thread per connection or pairing that owns its Winsock sockets and drives src/core/airplay's Session or Pairer.
// Nothing here blocks the JavaScript thread: the capability methods only queue, Pump() delivers what came back.
// The credentials of paired Apple TVs live in <kit>\airplay-pairings.json, pyatv's text per device id.

#include <filesystem>
#include <functional>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../../core/airplay/device.hpp"
#include "../../core/natives/airplay.hpp"

namespace ampify::win {

class AirPlayService final : public AirPlayHost {
public:
    using Emit = std::function<void(const std::string& payload)>;

    explicit AirPlayService(std::filesystem::path pairingsFile);
    ~AirPlayService() override;

    AirPlayService(const AirPlayService&) = delete;
    AirPlayService& operator=(const AirPlayService&) = delete;

    // JavaScript thread, regularly: sends the queued events to the elements (dispatch.airplay).
    void Pump(const Emit& emit);

    std::string AirPlayScan(const std::string& elementId) override;
    bool AirPlayPair(const std::string& elementId, const std::string& deviceId, const std::string& pin) override;
    bool AirPlayConnect(const std::string& elementId, const std::string& deviceId) override;
    void AirPlayDisconnect(const std::string& elementId) override;
    bool AirPlayCommand(const std::string& elementId, const std::string& command, double value) override;
    std::string AirPlayNowPlaying(const std::string& elementId) override;
    void AirPlayStop(const std::string& elementId) override;

    struct Discovery;
    class Link;

    // What a worker thread hands to the JavaScript thread.
    struct Event {
        std::string elementId;
        std::string json;         // the payload without "to"
        std::string deviceId;
        std::string credentials;  // a pairing that finished: to store
        std::string nowPlaying;   // a now-playing update: to keep for AirPlayNowPlaying
        uint64_t link = 0;        // the link that sent it: its events are dropped once it is closed
    };

private:
    std::string DevicesJson();
    std::optional<airplay::Device> FindDevice(const std::string& deviceId);
    std::map<std::string, std::string> Pairings() const;  // device id -> credentials text
    void StoreCredentials(const std::string& deviceId, const std::string& text);
    std::function<void(Event)> MakeSink(uint64_t link);
    void Close(std::map<std::string, std::unique_ptr<Link>>& links, const std::string& elementId);

    std::filesystem::path m_pairingsFile;
    Discovery* m_discovery = nullptr;  // kept until the process ends: DNS-SD callbacks may still arrive after a cancel
    std::set<std::string> m_scanners;
    std::map<std::string, std::unique_ptr<Link>> m_links;     // element id -> connection
    std::map<std::string, std::unique_ptr<Link>> m_pairings;  // element id -> pairing
    std::vector<std::unique_ptr<Link>> m_closing;             // stopping; dropped once their thread is over
    std::map<std::string, std::string> m_nowPlaying;          // element id -> JSON
    std::shared_ptr<std::mutex> m_eventsMutex = std::make_shared<std::mutex>();
    std::shared_ptr<std::vector<Event>> m_events = std::make_shared<std::vector<Event>>();
    size_t m_devicesSeen = 0;
    uint64_t m_lastLink = 0;
    std::set<uint64_t> m_liveLinks;  // the links not closed, whose events still count
};

}  // namespace ampify::win
