// Module spotify: Ampify.spotify, the Spotify app of this PC. Permission spotify.control. Natives:
// src/core/natives/spotify.cpp.

namespace ampify::prelude {

extern const char kSpotify[];
const char kSpotify[] = R"AMPIFYJS(
  const spotifyCalls = new Map();
  let spotifyNext = 1;

  const spotifyCall = (send) => {
    const id = spotifyNext++;
    return new Promise((resolve) => {
      spotifyCalls.set(id, resolve);
      try {
        send(id);
      } catch (error) {
        spotifyCalls.delete(id);
        throw error;
      }
    });
  };
  const spotifyRun = (action, argument = "") => spotifyCall((id) => native.spotifyRun(id, action, argument));
  const spotifyDid = async (action, argument) => (await spotifyRun(action, argument)).code === 0;
  const spotifyAsk = async (action, argument) => {
    const { code, out } = await spotifyRun(action, argument);
    if (code !== 0) return null;
    try {
      return JSON.parse(out);
    } catch {
      return null;
    }
  };

  const spotifyTrack = ({ uri, name, parent, contributors = [], metadata = [] }) => {
    const field = (wanted) => metadata.find(({ field }) => field === wanted)?.value;
    return {
      uri, title: text(name), artists: contributors.map((artist) => text(artist.name)), album: text(parent?.name ?? ""),
      durationMs: Number(field("duration")) || 0, explicit: field("content_ratings") === "CONTENT_RATING_EXPLICIT",
    };
  };

  Ampify.spotify = Object.freeze({
    // { running, signedIn, premium, elsewhere }. elsewhere: another device of this account is playing.
    async state() {
      const status = await spotifyAsk("status");
      if (!status?.running) return { running: false, signedIn: false, premium: false, elsewhere: false };
      if (!status.logged_in) return { running: true, signedIn: false, premium: false, elsewhere: false };
      const [account, list] = [await spotifyAsk("me"), await spotifyAsk("devices")];
      return {
        running: true, signedIn: true, premium: account?.product === "premium",
        elsewhere: Boolean(list?.devices?.some((device) => device.is_active && !device.is_self)),
      };
    },
    // { uri, playing }, or null when Spotify does not answer.
    async current() {
      const now = await spotifyAsk("now-playing");
      return now && { uri: now.currently_playing?.uri ?? "", playing: Boolean(now.currently_playing?.is_playing) };
    },
    // The songs found, ten at most: [{ uri, title, artists, album, durationMs, explicit }]; null when Spotify does not answer.
    async search(words) {
      const found = await spotifyAsk("search", text(words).replace(/\s+/g, " ").trim().replace(/^-+\s*/, ""));
      const uris = (found?.tracks ?? []).map(({ uri }) => uri).filter((uri) => /^spotify:track:\w{22}$/.test(uri)).slice(0, 10);
      if (uris.length === 0) return found && [];
      const details = await spotifyAsk("lookup", uris.join(" "));
      return details && (details.entities ?? []).filter(({ name }) => name).map(spotifyTrack);
    },
    play: (uri) => spotifyDid("play", text(uri)),
    pause: () => spotifyDid("pause"),
    resume: () => spotifyDid("resume"),
    seek: (ms) => spotifyDid("seek", String(Math.max(0, Math.round(Number(ms) || 0)))),
    // In the volume mixer of Windows. Resolves once done, which waits until Spotify has a sound there.
    mute: async (muted) => (await spotifyCall((id) => native.spotifyMute(id, Boolean(muted)))).code === 0,
  });

  dispatch.spotifyDone = (payload) => {
    const { id, code, out } = JSON.parse(payload);
    const resolve = spotifyCalls.get(id);
    spotifyCalls.delete(id);
    resolve?.({ code, out });
  };
)AMPIFYJS";

}  // namespace ampify::prelude
