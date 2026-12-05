// Module airplay: Ampify.airplay, a remote for HomePods and Apple TVs on the local network. Natives:
// src/core/natives/airplay.cpp. The host sends the events to every element, so each one names its element.

namespace ampify::prelude {

extern const char kAirPlay[];
const char kAirPlay[] = R"AMPIFYJS(
  const airplayHandlers = { devices: [], pairing: [], connection: [], nowPlaying: [] };
  const airplayCommand = (name, value) => native.airplayCommand(name, value);

  Ampify.airplay = {
    // Starts looking for devices; returns the ones found so far, [{ id, name, kind, model, canControl, needsPin,
    // paired }]. Later ones come through on("devices", fn).
    scan: () => JSON.parse(native.airplayScan()),
    // Apple TV: pair(id) makes the TV show a PIN, pair(id, pin) finishes. A HomePod needs no pairing.
    pair(deviceId, pin) {
      return native.airplayPair(text(deviceId), pin === undefined || pin === null ? "" : text(pin).trim());
    },
    connect: (deviceId) => native.airplayConnect(text(deviceId)),
    disconnect: () => native.airplayDisconnect(),
    // { title, artist, album, state, positionMs, durationMs, volume } of the connected device, or null.
    nowPlaying: () => JSON.parse(native.airplayNowPlaying()),
    play: () => airplayCommand("play", 0),
    pause: () => airplayCommand("pause", 0),
    playPause: () => airplayCommand("playPause", 0),
    next: () => airplayCommand("next", 0),
    previous: () => airplayCommand("previous", 0),
    // percent: 0 to 100, the device's own volume.
    setVolume(percent) {
      if (typeof percent !== "number" || !Number.isFinite(percent)) throw new TypeError("airplay.setVolume expects a number");
      return airplayCommand("volume", Math.min(100, Math.max(0, percent)));
    },
    // type: "devices", "pairing", "connection" or "nowPlaying". Returns a function that removes fn.
    on(type, fn) {
      const list = airplayHandlers[type];
      if (!list) throw new TypeError("airplay.on: unknown event " + text(type));
      if (typeof fn !== "function") throw new TypeError("airplay.on expects a function");
      list.push(fn);
      return () => {
        const at = list.indexOf(fn);
        if (at >= 0) list.splice(at, 1);
      };
    },
  };

  dispatch.airplay = (payload) => {
    const event = JSON.parse(payload);
    if (event.to !== native.airplayOwner) return;
    delete event.to;
    for (const fn of (airplayHandlers[event.type] || []).slice()) runGuarded("airplay " + event.type, fn, [event]);
  };
)AMPIFYJS";

}  // namespace ampify::prelude
