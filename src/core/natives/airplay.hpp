#pragma once

// The optional host service behind Ampify.airplay (permission airplay.control): finds AirPlay receivers on the local
// network, pairs with an Apple TV, and remote-controls a HomePod or Apple TV (src/core/airplay, src/win/airplay_*).
// What happens later comes back as dispatch.airplay({ to, type, ... }) on the JavaScript thread.

#include <string>
#include <string_view>

namespace ampify {

struct AirPlayHost {
    static constexpr std::string_view kCapabilityName = "airplay";
    virtual ~AirPlayHost() = default;

    // Starts looking for devices, once per process; answers the ones found so far as a JSON array (device::DeviceJson).
    virtual std::string AirPlayScan(const std::string& elementId) = 0;
    // An empty `pin` starts the pairing (the Apple TV shows a PIN); the PIN then finishes it.
    virtual bool AirPlayPair(const std::string& elementId, const std::string& deviceId, const std::string& pin) = 0;
    virtual bool AirPlayConnect(const std::string& elementId, const std::string& deviceId) = 0;
    virtual void AirPlayDisconnect(const std::string& elementId) = 0;
    // command: play, pause, playPause, next, previous, or volume with `value` from 0 to 100.
    virtual bool AirPlayCommand(const std::string& elementId, const std::string& command, double value) = 0;
    // The element's device's now-playing JSON, or "null".
    virtual std::string AirPlayNowPlaying(const std::string& elementId) = 0;
    // The element stops: no more connection, pairing, nor devices sent to it.
    virtual void AirPlayStop(const std::string& elementId) { AirPlayDisconnect(elementId); }
};

}  // namespace ampify
