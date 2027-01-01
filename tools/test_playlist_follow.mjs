// Import playlists (examples/playlist-import) with what it asks for made up here: Apple's playlists and catalog, Deezer, and a
// clock of its own. The files and links it reads, and a playlist kept up to date from one pass to the next. Node only:
//
//     node --test tools/test_playlist_follow.mjs

import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync } from "node:fs";

const APP = "../examples/playlist-import/";
const SHOWN_MS = 15000;  // Apple Music writes its library file that long after a change

// Deezer has the songs under 1, 2, 3…; Apple has each one under 1000 more.
const TITLES = ["", "HUMBLE.", "SICKO MODE", "Redbone", "Nights", "Espresso", "Kill Bill", "Lose Yourself", "Say So", "Bad Habit", "Ivy", "Pink + White", "Self Control"];
const isrcOf = (id) => "USTST27" + String(id).padStart(5, "0");

// A song that moves gets a new entry; Apple still takes the old one in what follows.
const renamed = new Map();
const latest = (entry) => { while (renamed.has(entry)) entry = renamed.get(entry); return entry; };
const apple = { entries: [], shown: [], next: 1, made: 0, name: "", refuses: new Set(), calls: [] };
const deezer = { ids: [], name: "Rap", down: false };
const kept = { storage: new Map(), cache: new Map() };
const logged = [];

const show = () => { const now = [...apple.entries]; setTimeout(() => { apple.shown = now; }, SHOWN_MS); };
const change = (name, fn) => async (id, what, options = {}) => {
  assert.equal(id, "P1");
  apple.calls.push(name);
  const before = options.before ? apple.entries.findIndex(({ entry }) => entry === latest(options.before)) : apple.entries.length;
  assert.ok(before >= 0, "an entry that is there");
  fn([].concat(what).map(latest), before);
  show();
};
const VALUE_BYTES = 1 << 20;
const store = (map) => ({
  get: (key, fallback) => structuredClone(map.get(key) ?? fallback),
  set: (key, value) => {
    if (Buffer.byteLength(JSON.stringify(value)) > VALUE_BYTES) throw Object.assign(new Error("too large"), { name: "QuotaExceeded" });
    map.set(key, structuredClone(value));
    return true;
  },
  remove: (key) => map.delete(key),
});
// As Ampify does: an element has four requests at a time, and a fifth is refused.
const flying = { now: 0, most: 0 };
const counted = (functions) => Object.fromEntries(Object.entries(functions).map(([name, fn]) => [name, async (...given) => {
  if (flying.now >= 4) throw new RangeError("too many requests in flight");
  flying.now += 1;
  flying.most = Math.max(flying.most, flying.now);
  try {
    await new Promise((resolve) => setImmediate(resolve));
    return await fn(...given);
  } finally {
    flying.now -= 1;
  }
}]));
const json = (value) => ({ status: 200, text: JSON.stringify(value) });

globalThis.Ampify = {
  log: (line) => logged.push(line),
  storage: store(kept.storage),
  cache: store(kept.cache),
  storefront: "us",
  playlists: counted({
    list: async () => (apple.made ? [{ id: "P1", name: apple.name, count: apple.shown.length, mine: true }] : []),
    tracks: async (id) => (id === "P1" ? apple.shown.map(({ entry, id: catalogId }) => ({ entry, catalogId })) : null),
    edit: async (id, { name }) => { apple.name = name; },
    add: change("add", (ids, at) => {
      apple.entries.splice(at, 0, ...ids.filter((id) => !apple.refuses.has(id)).map((id) => ({ id, entry: "e" + apple.next++ })));
    }),
    remove: change("remove", (entries) => { apple.entries = apple.entries.filter(({ entry }) => !entries.includes(entry)); }),
    move: change("move", (entries, at) => {
      const { entry: before } = apple.entries[at];
      const moved = apple.entries.filter(({ entry }) => entries.includes(entry));
      apple.entries = apple.entries.filter(({ entry }) => !entries.includes(entry));
      apple.entries.splice(apple.entries.findIndex(({ entry }) => entry === before), 0, ...moved.map(({ id, entry }) => {
        renamed.set(entry, "e" + apple.next++);
        return { id, entry: renamed.get(entry) };
      }));
    }),
  }),
  music: counted({
    songs: async ({ isrc = [] }) => isrc.map((code) => ({ code, id: Number(code.slice(7)) })).filter(({ id }) => TITLES[id]).map(({ code, id }) => ({
      id: String(1000 + id), isrc: code, title: TITLES[id], artist: "Artist " + id, album: "Album", durationMs: 200000, rating: "", date: "2020-01-01",
      playable: true, artwork: "", albumArtist: "Artist " + id, albumDate: "2020-01-01", compilation: false, single: false, upc: "",
    })),
    search: async () => [],
  }),
  http: counted({
    async get(url) {
      if (url.includes("link.deezer.com")) return { status: 0, text: "", location: "https://www.deezer.com/playlist/77?utm=1" };
      if (deezer.down) return { status: 0, text: "no answer" };
      if (url.includes("itunes.apple.com") || url.includes("/search?")) return json({ results: [], data: [] });
      if (url.includes("/tracks?")) {
        return json({ data: deezer.ids.map((id) => ({
          id, title: TITLES[id] || "Unknown " + id, artist: { name: "Artist " + id }, album: { title: "Album" }, duration: 200, isrc: isrcOf(id),
        })) });
      }
      return json({ title: deezer.name, nb_tracks: deezer.ids.length, checksum: deezer.ids.join("-") + deezer.name });
    },
  }),
};

const { isLink, playlistIn, file, services } = await import(APP + "sources/index.js");
const { allOf, fieldsOf, firstOf, textOf } = await import(APP + "sources/protobuf.js");
const lists = await import(APP + "lib/lists.js");
const { check, choose } = await import(APP + "lib/follow.js");
const { findSongs } = await import(APP + "lib/find.js");
const imports = await import(APP + "lib/imports.js");
const spotify = await import(APP + "sources/spotify.js");

// Waits for `work` on the clock of the test.
async function until(t, work) {
  let over = false;
  Promise.resolve(work).finally(() => { over = true; }).catch(() => {});
  for (let i = 0; i < 6000 && !over; i++) {
    for (let j = 0; j < 40; j++) await Promise.resolve();
    await new Promise((resolve) => setImmediate(resolve));
    t.mock.timers.tick(100);
  }
  assert.ok(over, "it ends");
  return work;
}
const settles = (t, holds) => until(t, (async () => { while (!holds()) await new Promise((resolve) => setTimeout(resolve, 100)); })());

// Apple's playlists for the imports, as many as are made. options: { shownMs, add(id), cover(address) }, the two called first.
function manyPlaylists(t, { shownMs = SHOWN_MS, add = () => {}, cover = () => {} } = {}) {
  const made = [];
  const { playlists } = Ampify;
  Ampify.playlists = counted({
    list: async () => made.map(({ id, name, shown }) => ({ id, name, count: shown.length, mine: true })),
    tracks: async (id) => made.find((one) => one.id === id).shown,
    create: async (details) => {
      cover(details.cover);
      made.push({ id: "P" + (made.length + 10), name: details.name, cover: details.cover, entries: [], shown: [] });
      return made.at(-1).id;
    },
    add: async (id, songs) => {
      add(id);
      const one = made.find((other) => other.id === id);
      one.entries = [...one.entries, ...songs.map((catalogId) => ({ entry: "m" + apple.next++, catalogId }))];
      const now = one.entries;
      setTimeout(() => { one.shown = now; }, shownMs);
    },
  });
  t.after(() => {
    Ampify.playlists = playlists;
    for (const { id } of [...imports.all()]) imports.drop(id);
    for (const { uid } of [...lists.all()]) lists.forget(uid);
    logged.length = 0;
  });
  return made;
}
const LINK = "https://www.deezer.com/playlist/77";

const flat = (read) => read.map(({ name, keys, tracks }) => [name, ...keys.map((key) => {
  const { title, artists, ms, isrc } = tracks.get(key);
  return [title, artists.join("+"), ms / 1000, isrc].join("|");
})]);

test("a link names its playlist, whatever its form", async () => {
  const id = "37i9dQZF1DX0XUsuxWHRQd";
  for (const link of [`https://open.spotify.com/playlist/${id}?si=abc`, `https://open.spotify.com/intl-fr/playlist/${id}`, `spotify:playlist:${id}`,
    `  https://open.spotify.com/user/me/playlist/${id} `]) {
    assert.deepEqual(await playlistIn(link), { service: "spotify", id }, link);
  }
  assert.deepEqual(await playlistIn("https://www.deezer.com/en/playlist/908622995"), { service: "deezer", id: "908622995" });
  assert.deepEqual(await playlistIn("https://link.deezer.com/s/30abc"), { service: "deezer", id: "77" });
  assert.deepEqual(await playlistIn("https://music.youtube.com/playlist?list=PL4fGSI1pDJn6O1LS0XSdF3RyO0Rq_LDeI&si=x"),
    { service: "youtube", id: "PL4fGSI1pDJn6O1LS0XSdF3RyO0Rq_LDeI" });
  for (const other of ["", "hello", "https://open.spotify.com/album/" + id, "https://example.com/playlist/123", "https://www.deezer.com/track/12"]) {
    assert.equal(isLink(other), false, other);
    assert.equal(await playlistIn(other), null, other);
  }
});

test("every service says when it cannot be reached", async (t) => {
  const { http } = Ampify;
  t.after(() => { Ampify.http = http; });
  const silent = async () => ({ status: 0, text: "no answer" });
  Ampify.http = { get: silent, post: silent };
  for (const [name, service] of Object.entries(services)) await assert.rejects(service.read("77", ""), { kind: "network" }, name);
});

test("a file of each kind is read", () => {
  const exportify = 'Track URI,Track Name,Album Name,Artist Name(s),Duration (ms),Explicit\r\n'
    + 'spotify:track:7KXjTSCq5nL1LoYtL7XAwS,"HUMBLE.","DAMN.",Kendrick Lamar,177000,true\r\n'
    + 'spotify:track:2xLMifQCjDGFmkHkpNLD9h,"SICKO ""MODE""\nlive",ASTROWORLD,"Travis Scott, Drake",312820,false\r\n';
  assert.deepEqual(flat(file.read({ name: "Road_trip.csv", text: exportify })),
    [["Road trip", "HUMBLE.|Kendrick Lamar|177|", 'SICKO "MODE"\nlive|Travis Scott+Drake|312.82|']]);
  const several = "Playlist name;Title;Artist;ISRC;Duration\nA;Nights;Frank Ocean;US-UM7-16-08000;5:07\nB;Ivy;Frank Ocean;;249\nA;Nights;Frank Ocean;USUM71608000;5:07\n";
  assert.deepEqual(flat(file.read({ name: "x.csv", text: several })),
    [["A", "Nights|Frank Ocean|307|USUM71608000", "Nights|Frank Ocean|307|USUM71608000"], ["B", "Ivy|Frank Ocean|249|"]]);
  const account = JSON.stringify({ playlists: [{ name: "Gym", items: [{ track: { trackName: "Say So", artistName: "Doja Cat", albumName: "Hot Pink" } }, { episode: {} }] }] });
  assert.deepEqual(flat(file.read({ name: "Playlist1.json", text: account })), [["Gym", "Say So|Doja Cat|0|"]]);
  const liked = JSON.stringify({ tracks: [{ artist: "SZA", album: "SOS", track: "Kill Bill", uri: "spotify:track:1Qrg8KqiBpW07V7PNxwwwL" }] });
  assert.deepEqual(flat(file.read({ name: "YourLibrary.json", text: liked })), [["YourLibrary", "Kill Bill|SZA|0|"]]);
  const m3u = "#EXTM3U\n#EXTINF:235,Childish Gambino - Redbone\nC:\\Music\\Redbone.mp3\n#EXTINF:-1,Steve Lacy – Bad Habit\nhttps://example.com/b.mp3\n";
  assert.deepEqual(flat(file.read({ name: "mix.m3u8", text: m3u })), [["mix", "Redbone|Childish Gambino|235|", "Bad Habit|Steve Lacy|0|"]]);
  assert.deepEqual(flat(file.read({ name: "a.txt", text: "Eminem - Lose Yourself\n\nnot a song\n" })), [["a", "Lose Yourself|Eminem|0|"]]);
  for (const text of ["", "{broken", "a,b,c\n1,2,3\n", "[]", "null"]) {
    assert.throws(() => file.read({ name: "x.csv", text }), /changed/, text);
  }
});

test("a binary answer is read field by field, and one cut short is refused", () => {
  const bytes = (...values) => String.fromCharCode(...values);
  const message = bytes(8, 172, 2, 18, 3, 0xc3, 0xa9) + "!" + bytes(18, 1) + "b" + bytes(33, 0, 0, 0, 0, 0, 0, 0, 0);
  const fields = fieldsOf(message);
  assert.equal(firstOf(fields, 1), 300);
  assert.deepEqual(allOf(fields, 2).map(textOf), ["é!", "b"]);
  assert.equal(firstOf(fields, 9, "none"), "none");
  assert.equal(firstOf(fieldsOf(bytes(8, 128, 128, 128, 128, 16)), 1), 2 ** 32);
  for (const broken of [bytes(8), bytes(18, 9, 65), bytes(8, 255), bytes(11)]) assert.throws(() => fieldsOf(broken), RangeError);
});

test("every language has every text, with the same places to fill", async () => {
  const folder = new URL(APP + "ui/languages/", import.meta.url);
  const read = async (code) => (await import(new URL(code + ".js", folder))).default;
  const english = await read("en");
  const places = (line) => [...new Set(line.match(/\{\w+\}/g))].sort().join();
  const codes = readdirSync(folder).map((name) => name.replace(".js", ""));
  assert.equal(codes.length, 10);
  for (const code of codes) {
    const texts = await read(code);
    assert.deepEqual(Object.keys(texts).sort(), Object.keys(english).sort(), code);
    for (const [key, line] of Object.entries(texts)) {
      assert.equal(places(line), places(english[key]), `${code} ${key}`);
      const forms = english[key].includes("|") ? { ru: 3, ja: 1, zh: 1, ko: 1 }[code] ?? 2 : 1;
      assert.equal(line.split("|").length, forms, `${code} ${key}`);
    }
  }
});

// The iTunes Store's search never names an explicit song: it has the clean version alone, under 2001.
test("an explicit song is not taken for its clean version, whichever search answers", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  const { music, http } = Ampify;
  const songOf = (id, rating) => ({
    id, isrc: "", title: "HUMBLE.", artist: "Artist 1", album: "Album", durationMs: 200000, rating, date: "2020-01-01", playable: true, artwork: "",
    albumArtist: "Artist 1", albumDate: "2020-01-01", compilation: false, single: false, upc: "",
  });
  const CLEAN = songOf("2001", "clean");
  let refusedMs = 0;
  const asked = [];
  Ampify.music = {
    songs: async ({ ids = [] }) => (ids.includes("2001") ? [CLEAN] : []),
    search: async () => {
      asked.push("catalog");
      if (refusedMs) throw Object.assign(new Error("refused"), { waitMs: refusedMs });
      return [CLEAN, songOf("1001", "explicit")];
    },
  };
  Ampify.http = {
    get: async (url) => {
      if (!url.includes("itunes.apple.com")) return json({ data: [] });
      asked.push("shop");
      return json({ results: [{ trackId: 2001 }] });
    },
  };
  const find = async (explicit) => {
    const end = { asked: asked.length };
    const tracks = new Map([["k", { title: "HUMBLE.", artists: ["Artist 1"], album: "", ms: 200000, explicit, isrc: "", upc: "" }]]);
    const work = findSongs(tracks, { onFound: (_, { id }) => { end.found = id; }, onLeft: (_, songs) => { end.left = songs.map(({ id }) => id); } });
    let done = false;
    work.finally(() => { done = true; });
    while (!done) {
      await new Promise((resolve) => setImmediate(resolve));
      t.mock.timers.tick(100);
    }
    return { found: end.found, left: end.left, asked: asked.slice(end.asked).join(" "), ...(await work) };
  };
  try {
    assert.deepEqual(await find(true), { found: "1001", left: undefined, asked: "catalog", waitMs: 0 });
    assert.deepEqual(await find(null), { found: "1001", left: undefined, asked: "catalog", waitMs: 0 });
    assert.deepEqual(await find(false), { found: "2001", left: undefined, asked: "shop", waitMs: 0 });
    const { get } = Ampify.http;
    Ampify.http.get = async (url) => (url.includes("itunes.apple.com") ? (asked.push("shop"), json({ results: [] })) : get(url));
    CLEAN.rating = "";
    assert.deepEqual(await find(false), { found: "2001", left: undefined, asked: "shop catalog", waitMs: 0 }, "the shop lacks it");
    Object.assign(Ampify.http, { get });
    CLEAN.rating = "clean";
    refusedMs = 60000;
    for (const explicit of [true, null]) {
      const { found, left, waitMs } = await find(explicit);
      assert.deepEqual({ found, left, waitMs }, { found: undefined, left: ["2001"], waitMs: 60000 }, "asked again later");
    }
  } finally {
    Object.assign(Ampify, { music, http });
  }
});

test("a playlist is kept up to date, pass after pass", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  const pass = (options) => until(t, check("L1", { byUser: true, ...options }));
  const titles = () => apple.entries.map(({ id }) => TITLES[id - 1000] || id);
  const named = (...ids) => ids.map((id) => TITLES[id]);
  apple.made = 1;
  apple.name = "Rap";
  lists.save("L1", { service: "deezer", source: "77", name: "Rap", cover: "", playlist: "P1", follow: true, revision: "", count: 0, missing: 0 });

  deezer.ids = [1, 2, 3, 2];
  await pass();
  assert.deepEqual(titles(), named(1, 2, 3, 2), "made in order, with what is there twice");
  assert.deepEqual([lists.get("L1").failed, lists.get("L1").open, logged], ["", false, []]);

  apple.calls = [];
  await pass();
  assert.deepEqual(apple.calls, [], "nothing new changes nothing");

  // The user's own song stays where it was put.
  await globalThis.Ampify.playlists.add("P1", ["1012"], { before: apple.entries[1].entry });
  t.mock.timers.tick(SHOWN_MS);
  deezer.ids = [4, 1, 3, 2, 5];
  await pass();
  assert.deepEqual(titles().filter((title) => title !== TITLES[12]), named(4, 1, 3, 2, 5));
  assert.ok(titles().includes(TITLES[12]));
  assert.equal(titles()[titles().indexOf(TITLES[1]) + 1], TITLES[12]);

  // A song Apple does not have waits for the user, who picks one.
  deezer.ids = [4, 1, 50, 3, 2, 5];
  deezer.name = "Rap US";
  await pass();
  assert.equal(lists.get("L1").missing, 1);
  assert.equal(apple.name, "Rap US");
  await until(t, choose("L1", "50", { id: "1010", title: TITLES[10], album: "", artwork: "" }));
  assert.equal(lists.get("L1").missing, 0);
  assert.equal(titles()[titles().indexOf(TITLES[1]) + 1], TITLES[10], "after the song it follows");

  // A song Apple does not take is said, and the others go in.
  apple.refuses.add("1006");
  deezer.ids = [4, 1, 50, 3, 2, 5, 6, 7];
  await pass();
  assert.ok(!titles().includes(TITLES[6]) && titles().includes(TITLES[7]));
  assert.equal(lists.bodyOf("L1").missing["6"].refused, true);
  apple.refuses.clear();

  // A service that does not answer empties nothing.
  const before = titles();
  deezer.down = true;
  await pass();
  assert.deepEqual([titles(), lists.get("L1").failed], [before, "network"]);
  deezer.down = false;
  logged.length = 0;

  // Most of it gone at once: nothing goes before the user says so.
  deezer.ids = [1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 50, 50, 50, 50, 50];
  await pass();
  const full = titles();
  deezer.ids = [1];
  await pass();
  assert.deepEqual(titles(), full);
  assert.ok(lists.get("L1").hold > 10);
  await pass({ sure: true });
  assert.deepEqual(titles().sort(), named(1, 12).sort(), "the user's own song is still there");
  assert.deepEqual([lists.get("L1").hold, lists.get("L1").failed, logged], [0, "", []]);

  // The user deleted the playlist in Apple Music.
  const { tracks } = globalThis.Ampify.playlists;
  globalThis.Ampify.playlists.tracks = async () => null;
  deezer.ids = [1, 2];
  await pass();
  globalThis.Ampify.playlists.tracks = tracks;
  assert.deepEqual([lists.get("L1").gone, lists.get("L1").follow], [true, false]);
});

test("a large list is kept whole, and nothing of it stays once forgotten", (t) => {
  manyPlaylists(t);
  const before = kept.cache.size;
  const keys = Array.from({ length: 10500 }, (_, at) => "7KXjTSCq5nL1LoYt" + String(at).padStart(6, "0"));
  const copy = keys.map((key, at) => ({ key, id: String(1440000000 + at), entry: `${String(at).padStart(16, "0")}-${String(at).padStart(16, "A")}`, as: undefined }));
  const choice = { id: "1440881684", title: "Émotions 😀".repeat(5), artist: "Artist", album: "Album", durationMs: 1, artwork: "https://is1-ssl.mzstatic.com/" + "a".repeat(120) };
  const missing = Object.fromEntries(keys.slice(0, 900).map((key) => [key, { title: "A title", artists: ["Artist"], choices: Array(5).fill(choice) }]));
  lists.save("big", { name: "Big" });
  lists.saveBody("big", { keys, copy, songs: {}, missing, log: [] });
  assert.deepEqual(lists.bodyOf("big"), { keys, copy, songs: {}, missing, log: [] });
  lists.saveBody("big", { keys: ["a"], copy: [], songs: {}, missing: {}, log: [] });
  assert.deepEqual(lists.bodyOf("big"), { keys: ["a"], copy: [], songs: {}, missing: {}, log: [] });
  lists.forget("big");
  assert.equal(kept.cache.size, before);
});

test("a playlist Apple made is never made twice", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  let fails = true;
  const made = manyPlaylists(t, { add: () => { if (fails) throw new Error("Apple's engine did not answer"); } });
  Object.assign(deezer, { ids: [1, 2], name: "Rap" });
  const { job } = await until(t, imports.fromLink(LINK));
  await settles(t, () => job.state === "ready");
  await until(t, imports.make(job.id));
  assert.deepEqual([job.state, made.length, lists.get(job.uid).playlist, lists.get(job.uid).open], ["done", 1, made[0].id, true]);
  fails = false;
  await until(t, check(job.uid));
  assert.deepEqual([made[0].entries.map(({ catalogId }) => catalogId), made.length], [["1001", "1002"], 1]);

  assert.deepEqual(await until(t, imports.fromLink(LINK)), { uid: job.uid });
  lists.forget(job.uid);
  const again = await until(t, imports.fromLink(LINK));
  assert.ok(again.job && again.job !== job, "one forgotten is begun anew");
  await settles(t, () => again.job.state === "ready");  // the searches of the next tests wait for it
});

test("another cover is tried when the picture is what failed, and only then", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  for (const [name, states] of [["CoverRefused", "done"], ["Error", "failed"]]) {
    await t.test(name, async (part) => {
      const asked = [];
      const made = manyPlaylists(part, {
        cover: (address) => { if (asked.push(address) === 1) throw Object.assign(new Error("no"), { name }); },
      });
      deezer.ids = [1];
      const { job } = await until(t, imports.fromLink(LINK));
      await settles(t, () => job.state === "ready");
      job.cover = "https://cdn-images.dzcdn.net/a.jpg";
      await until(t, imports.make(job.id));
      assert.deepEqual([job.state, asked.length, made.length], name === "Error" ? [states, 1, 0] : [states, 2, 1]);
      assert.equal(lists.all().length, made.length);
    });
  }
});

test("songs that Apple is late to write down are not taken for refused", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  const made = manyPlaylists(t, { shownMs: 70000 });
  deezer.ids = [1, 2];
  const { job } = await until(t, imports.fromLink(LINK));
  await settles(t, () => job.state === "ready");
  await until(t, imports.make(job.id));
  assert.deepEqual([lists.get(job.uid).failed, lists.get(job.uid).missing], ["apple", 0]);
  await new Promise((resolve) => { setTimeout(resolve, 20000); t.mock.timers.tick(20000); });
  await until(t, check(job.uid));
  assert.deepEqual([lists.get(job.uid).failed, lists.get(job.uid).open, lists.bodyOf(job.uid).copy.length, made[0].entries.length], ["", false, 2, 2]);
});

test("a file of many playlists asks for no more at a time than Ampify allows", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  const made = manyPlaylists(t);
  const names = Array.from({ length: 9 }, (_, at) => "List " + at);
  const rows = names.map((name, at) => `${name};${TITLES[at + 1]};Artist ${at + 1};${isrcOf(at + 1)};200`);
  Ampify.fs = { openText: async () => ({ name: "x.csv", text: ["Playlist name;Title;Artist;ISRC;Duration", ...rows].join("\n") }) };
  flying.most = 0;
  const { jobs } = await until(t, imports.fromFile());
  await settles(t, () => jobs.every(({ state }) => state === "ready"));
  await until(t, Promise.all(jobs.map(({ id }) => imports.make(id))));
  assert.deepEqual([made.map(({ name }) => name).sort(), made.every(({ entries }) => entries.length === 1)], [names, true]);
  assert.deepEqual([flying.most <= 3, logged], [true, []]);
});

test("what Apple refused to search for is looked for later, in a file's playlist too", async (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  const made = manyPlaylists(t);
  const { music } = Ampify;
  t.after(() => { Ampify.music = music; });
  let refused = true;
  Ampify.music = {
    songs: async () => [],
    search: async () => {
      if (refused) throw Object.assign(new Error("refused"), { waitMs: 600000 });
      return [{ id: "1003", isrc: "", title: "Redbone", artist: "Childish Gambino", album: "A", durationMs: 200000, rating: "", date: "", playable: true, artwork: "",
        albumArtist: "Childish Gambino", albumDate: "", compilation: false, single: false, upc: "" }];
    },
  };
  Ampify.fs = { openText: async () => ({ name: "a.txt", text: "Childish Gambino - Redbone\n" }) };
  const { jobs: [job] } = await until(t, imports.fromFile());
  await settles(t, () => job.state === "ready");
  await until(t, imports.make(job.id));
  const list = () => lists.get(job.uid);
  assert.deepEqual([list().later, list().retryAt > Date.now() + 500000], [true, true]);
  refused = false;
  await until(t, check(job.uid));
  assert.deepEqual([list().later, list().missing, made[0].entries.map(({ catalogId }) => catalogId)], [false, 0, ["1003"]]);
});

test("a token is found although the first track was taken down", async (t) => {
  const { http } = Ampify;
  t.after(() => { Ampify.http = http; });
  const asked = [];
  const page = (pageProps) => ({ status: 200, text: `<script id="__NEXT_DATA__" type="application/json">${JSON.stringify({ props: { pageProps } })}</script>` });
  Ampify.http = {
    get: async (url) => {
      asked.push(url.split("/").at(-1));
      return page(asked.length === 1 ? { status: 404 } : { state: { settings: { session: { accessToken: "x", accessTokenExpirationTimestampMs: Date.now() + 3600000 } } } });
    },
    post: async () => ({ status: 200, text: "" }),
  };
  assert.equal((await spotify.describe(["gone", "there", "other"])).size, 0);
  assert.deepEqual(asked, ["gone", "there"]);
});
