// Module music: Ampify.music, what Apple knows about catalog songs. analysis gives Apple's own audio analysis (tempo,
// key, beat and bar grid, loudness, vocal activity, energy, valence...), mood reads a mood from it, find gives the
// page and the artwork of a name, beat says where the song is between two beats.
// Natives: src/core/natives/music.cpp. Permission player.read.

namespace ampify::prelude {

extern const char kMusic[];
const char kMusic[] = R"AMPIFYJS(
  const MOOD_LINE = 0.5;  // valence and energy run from 0 to 1: above the middle is bright, or lively

  // The storefront given, or the user's.
  const storefrontOf = (options) => {
    const given = options && options.storefront;
    if (typeof given === "string" && /^[a-z]{2}$/i.test(given)) return given.toLowerCase();
    return Ampify.storefront;
  };

  // A section value of Apple's analysis ({beginning, main, ending}), the main one by default.
  const section = (value, part) => (value && typeof value === "object" ? value[part || "main"] : undefined);

  // Valence (sad to happy) against energy (calm to lively), the two axes of the usual mood map.
  const moodOf = (analysis, part) => {
    if (!analysis || typeof analysis !== "object") return null;
    const valence = section(analysis.valence, part);
    const energy = section(analysis.energy, part);
    if (typeof valence !== "number" || typeof energy !== "number") return null;
    if (valence >= MOOD_LINE) return energy >= MOOD_LINE ? "happy" : "calm";
    return energy >= MOOD_LINE ? "tense" : "sad";
  };

  const LONGEST_WAIT_MS = 5000;  // a search waits its turn by itself up to this; longer, the element has to know

  const artworkOf = (address, options) => {
    const side = Math.min(3000, Math.max(50, Math.round(Number(options.size)) || 600));
    return address.replace("{w}", side).replace("{h}", side);
  };
  const songsIn = (answer, options) =>
    JSON.parse(answer.text).songs.map((song) => ({ ...song, artwork: artworkOf(song.artwork, options) }));

  Ampify.music = Object.freeze({
    // ids: catalog ids (track.catalogId, a queue entry's catalogId), one or a list. Resolves with an object keyed by
    // id; a song Apple has not analysed is missing from it. Rejects with the reason when Apple cannot be reached.
    analysis(ids, options = {}) {
      const list = (Array.isArray(ids) ? ids : [ids]).map((id) => text(id)).filter((id) => /^\d{1,20}$/.test(id));
      if (list.length === 0) return Promise.resolve({});
      return dispatch.request(() => native.musicAnalysis(list.join(","), storefrontOf(options))).then((answer) => {
        if (answer.status !== 200) throw new Error("music.analysis: " + answer.text);
        const items = JSON.parse(answer.text).items || {};
        for (const id of Object.keys(items)) items[id].mood = moodOf(items[id]);
        return items;
      });
    },
    // The same song in Apple's "explicit" or "clean" version: { id, title, artist, album, rating }, or null when Apple
    // has no other version and when the song is in that one already. Rejects when Apple cannot be reached.
    twin(id, rating = "explicit", options = {}) {
      if (!/^\d{1,20}$/.test(text(id))) return Promise.resolve(null);
      return dispatch.request(() => native.musicTwin(text(id), text(rating), storefrontOf(options))).then((answer) => {
        if (answer.status !== 200) throw new Error("music.twin: " + answer.text);
        return JSON.parse(answer.text).twin;
      });
    },
    // The artist, album or song of that name in Apple's catalog: { id, name, artist, url, artwork, color }, or null.
    // wanted: { kind: "artist" | "album" | "song", name, artist }. options.size: the artwork's side in pixels, 600 by
    // default. Rejects when Apple cannot be reached.
    find(wanted, options = {}) {
      const { kind, name, artist } = wanted || {};
      return dispatch.request(() => native.musicFind(text(kind), text(name), text(artist ?? ""), storefrontOf(options)))
        .then((answer) => {
          if (answer.status !== 200) throw new Error("music.find: " + answer.text);
          const found = JSON.parse(answer.text).found;
          return found && { ...found, artwork: artworkOf(found.artwork, options) };
        });
    },
    // Songs of the catalog by their codes, in one request: codes is { isrc } (25 at most), { ids } (100) or { upc } (25
    // albums, all their songs). Resolves with [{ id, isrc, title, artist, album, durationMs, rating ("explicit", "clean" or
    // ""), date, playable, artwork, url, albumArtist, albumDate, compilation, single, upc }]; what Apple does not know is
    // missing, and one isrc may bring several songs.
    songs(codes, options = {}) {
      const key = ["isrc", "ids", "upc"].find((name) => codes && codes[name] !== undefined);
      const list = key ? [].concat(codes[key]).map((code) => text(code)) : [];
      return dispatch.request(() => native.musicSongs(text(key ?? ""), list.join(","), storefrontOf(options))).then((answer) => {
        if (answer.status !== 200) throw new Error("music.songs: " + answer.text);
        return songsIn(answer, options);
      });
    },
    // The songs a search finds, best first, in the same form. All the elements share Apple's limit: a search waits its
    // turn, and while Apple refuses them this rejects with an error whose waitMs says how long.
    async search(words, options = {}) {
      for (;;) {
        const answer = await dispatch.request(() => native.musicSearch(text(words), storefrontOf(options)));
        if (answer.status === 200) return songsIn(answer, options);
        const waitMs = answer.status === 429 ? Number(answer.text) : 0;
        if (!waitMs || waitMs > LONGEST_WAIT_MS) {
          const reason = waitMs ? "Apple takes no search for now" : answer.text;
          throw Object.assign(new Error("music.search: " + reason), { waitMs });
        }
        await new Promise((resolve) => setTimeout(resolve, waitMs));
      }
    },
    // "happy", "calm", "sad" or "tense", or null without valence and energy; part: "beginning", "main", "ending".
    mood: (analysis, part) => moodOf(analysis, part),
    // The beat now and those of the next seconds, in ms from now: from Apple's analysis of the song and the playback
    // position ("song"), else from the bass ("sound", with audio.analyze), else "none". { source } wants one alone.
    beat: (options) => JSON.parse(native.musicBeat(String((options && options.source) || ""))),
  });
)AMPIFYJS";

}  // namespace ampify::prelude
