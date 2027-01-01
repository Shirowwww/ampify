// Runs each example extension against a fake Ampify object, to check that the script does what its
// comments say and only uses the permissions its manifest declares. Node only, no dependency:
//
//     node --test tools/test_examples.mjs

import { test } from "node:test";
import assert from "node:assert/strict";
import { existsSync, readFileSync, readdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import vm from "node:vm";
import { createHash } from "node:crypto";

const examples = join(dirname(fileURLToPath(import.meta.url)), "..", "examples");
const releaseFacts = JSON.parse(readFileSync(join(dirname(fileURLToPath(import.meta.url)), "..", "facts", "release.json"), "utf8"));
const languages = releaseFacts.languages.map((language) => language.code);

// A stand-in for the kernel's Ampify object, following docs/extensions/api.md. Permission checks
// mirror the kernel: a function protected by a permission the manifest did not declare throws.
function fakeAmpify(manifest, storage = new Map()) {
  const granted = new Set(manifest.permissions ?? []);
  const logs = [];
  const stopHandlers = [];
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const ampify = {
    version: "0.1.0",
    kitApi: "1.0",
    log: (message) => logs.push(String(message)),
    onStop: (fn) => stopHandlers.push(fn),
    storage: {
      get: (key, fallback) => {
        need("storage");
        return storage.has(key) ? structuredClone(storage.get(key)) : fallback;
      },
      set: (key, value) => {
        need("storage");
        storage.set(key, structuredClone(value));
      },
      remove: (key) => {
        need("storage");
        storage.delete(key);
      },
    },
  };
  return { ampify, logs, stopHandlers };
}

function load(name) {
  const dir = join(examples, name);
  return {
    manifest: JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8")),
    source: readFileSync(join(dir, "main.js"), "utf-8"),
  };
}

function run(source, ampify) {
  vm.runInNewContext(source, { Ampify: ampify }, { filename: "main.js" });
}

test("hello-extension counts launches in storage and logs them", () => {
  const { manifest, source } = load("hello-extension");
  const storage = new Map();

  const first = fakeAmpify(manifest, storage);
  run(source, first.ampify);
  assert.deepEqual(first.logs, ["Hello, launch #1"]);
  assert.equal(storage.get("launches"), 1);

  const second = fakeAmpify(manifest, storage);
  run(source, second.ampify);
  assert.deepEqual(second.logs, ["Hello, launch #2"]);
  assert.equal(storage.get("launches"), 2);
});

test("hello-extension says goodbye when it stops", () => {
  const { manifest, source } = load("hello-extension");
  const fake = fakeAmpify(manifest);
  run(source, fake.ampify);

  assert.equal(fake.stopHandlers.length, 1);
  fake.stopHandlers[0]();
  assert.equal(fake.logs.at(-1), "Goodbye");
});

test("audio-meter logs the peak about once a second and reads loudness", () => {
  const { manifest, source } = load("audio-meter");
  const frames = [];
  const fake = fakeAmpify(manifest);
  fake.ampify.audio = {
    onFrame: (fn) => frames.push(fn),
    loudness: () => ({ momentary: -18.5, shortTerm: -17.2 }),
  };
  run(source, fake.ampify);
  assert.equal(fake.logs[0], 'loudness now: {"momentary":-18.5,"shortTerm":-17.2}');

  frames[0]({ bands: [], rms: 0.25, peak: 0.5, time: 1000 });
  frames[0]({ bands: [], rms: 0.1, peak: 0.9, time: 1400 });
  frames[0]({ bands: [], rms: 0.3, peak: 0.75, time: 2100 });
  assert.deepEqual(fake.logs.slice(1), ["peak 0.50, rms 0.25", "peak 0.75, rms 0.30"]);
});

// A fuller stand-in: player events, a clock, timers, config, POST, MD5, output files, a panel and the i18n texts.
// Every service checks the permission the kernel checks.
function serviceAmpify(manifest, { config = {}, storage = new Map(), state = null, language = "en", webp = false } = {}) {
  const granted = new Set(manifest.permissions ?? []);
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const world = {
    now: 1_700_000_000_000,
    logs: [],
    posts: [],
    postStatus: 200,
    postRejects: 0,  // the next posts Ampify refuses, as with too many requests in flight
    answers: {},
    opened: [],
    gets: [], checks: [], hostAnswer: {},
    getHeaders: [],
    getAnswer: () => ({ status: 0, text: "" }),
    forms: [],
    formAnswer: { status: 0, text: "" },
    gifs: [],  // the videos made GIFs, with their options
    webps: [],
    artwork: null,
    colours: null,  // { playing, catalog }: the main colour of the player's cover, and of the catalog's
    timeouts: [],
    notes: [],
    activities: [],
    cleared: 0,
    files: new Map(),
    writes: 0,
    panels: new Map(),
    handlers: { trackchange: [], statechange: [] },
    intervals: [],
    stops: [],
    state: state ?? { playing: false, positionMs: 0, durationMs: 0, track: null },
  };
  const texts = { fr: new Map(), en: new Map() };
  class FakeDate extends Date {
    static now() {
      return world.now;
    }
  }
  const ampify = {
    version: "0.1.0",
    kitApi: "1.0",
    log: (message) => world.logs.push(String(message)),
    onStop: (fn) => world.stops.push(fn),
    config: { get: (key, fallback) => (key in config ? config[key] : fallback), set: () => {} },
    storage: {
      get: (key, fallback) => {
        need("storage");
        return storage.has(key) ? structuredClone(storage.get(key)) : fallback;
      },
      set: (key, value) => {
        need("storage");
        storage.set(key, structuredClone(value));
      },
      remove: (key) => {
        need("storage");
        storage.delete(key);
      },
    },
    player: {
      state: () => {
        need("player.read");
        return structuredClone(world.state);
      },
      on: (event, fn) => {
        need("player.read");
        world.handlers[event].push(fn);
      },
      artwork: () => {
        need("player.read");
        return Promise.resolve(world.artwork && { ...world.artwork });
      },
    },
    discord: {
      setActivity: (activity) => {
        need("ipc.discord");
        world.activities.push(structuredClone(activity));
        return true;
      },
      clear: () => {
        need("ipc.discord");
        world.cleared++;
      },
    },
    http: {
      post: (url, body) => {
        need(`network:${new URL(url).host}`);
        world.posts.push({ url, body });
        if (world.postRejects > 0) {
          world.postRejects--;
          return Promise.reject(new RangeError("too many requests in flight (4 at most)"));
        }
        // world.answers: the answers of a Last.fm method, given in turn, the last one kept.
        const queue = world.answers[new URLSearchParams(body).get("method")];
        const answer = queue ? (queue.length > 1 ? queue.shift() : queue[0]) : { status: world.postStatus, text: "{}" };
        return Promise.resolve({ ...answer });
      },
      open: (url) => {
        need(`network:${new URL(url).host}`);
        world.opened.push(url);
        return true;
      },
      get: (url, options = {}) => {
        need(`network:${new URL(url).host}`);
        // Seen with an image of 2.6 MB: read as a text, it takes the memory of the extension and nothing ever answers.
        if (url.startsWith("https://envs.sh/")) return new Promise(() => {});
        world.gets.push(url);
        world.getHeaders.push(options.headers ?? null);
        // getAnswer may throw, as Ampify rejects a request when too many are in flight.
        return Promise.resolve().then(() => ({ ...world.getAnswer(url) }));
      },
      gifFromVideo: (url, options = {}) => {
        need(`network:${new URL(url).host}`);
        // A cover's link: hostAnswer, 200 unless the test says otherwise. It is no video: Ampify downloads it, then says so.
        if (/^https:\/\/(envs\.sh|pomf2\.lain\.la)\//.test(url)) {
          world.checks.push(url);
          if (typeof world.hostAnswer === "function") return Promise.resolve().then(world.hostAnswer);
          const status = world.hostAnswer?.status ?? 200;
          return Promise.reject(new Error("http.gifFromVideo: the video " + (status === 200 ? "could not be opened" : "answered " + status)));
        }
        world.gifs.push({ url, options: { ...options } });
        // gifAnswer may throw, as Ampify rejects a GIF that would pass its size limit.
        return Promise.resolve().then(() => (world.gifAnswer ? world.gifAnswer(options) : { type: "image/gif", base64: "R0lGODlh" }));
      },
      webpFromVideo: (url, options = {}) => {
        need(`network:${new URL(url).host}`);
        world.webps.push({ url, options: { ...options } });
        return Promise.resolve().then(() => (world.webpAnswer ? world.webpAnswer(options) : { type: "image/webp", base64: "UklGRg==" }));
      },
      postForm: (url, fields) => {
        need(`network:${new URL(url).host}`);
        world.forms.push({ url, fields: structuredClone(fields) });
        const answer = typeof world.formAnswer === "function" ? world.formAnswer(url) : world.formAnswer;
        return Promise.resolve({ ...answer });
      },
    },
    notify: (note) => {
      need("notifications");
      world.notes.push({ ...note });
    },
    crypto: { md5: (value) => createHash("md5").update(String(value), "utf8").digest("hex") },
    fs: {
      writeText: (name, value) => {
        need("fs.output");
        world.files.set(name, String(value));
        world.writes++;
        return true;
      },
    },
    ui: {
      panel: {
        register: (id, view) => {
          need("ui.panel");
          world.panels.set(id, structuredClone(view));
        },
      },
    },
    i18n: {
      language,
      define: (tables) => {
        for (const lang of ["fr", "en"]) {
          for (const [key, value] of Object.entries(tables[lang] ?? {})) texts[lang].set(key, value);
        }
      },
      t: (key, vars = {}) => {
        const pattern = texts[language].get(key) ?? texts.en.get(key) ?? key;
        return pattern.replace(/\{(\w+)\}/g, (whole, name) => (name in vars ? String(vars[name]) : whole));
      },
    },
  };
  const context = {
    Ampify: ampify,
    Date: FakeDate,
    setInterval: (fn, ms) => world.intervals.push({ fn, ms }) - 1,
    clearInterval: (id) => {
      if (world.intervals[id]) world.intervals[id].fn = () => {};
    },
    setTimeout: (fn, ms) => world.timeouts.push({ fn, ms }),
  };
  if (!webp) delete ampify.http.webpFromVideo;  // as an Ampify up to 1.9.7
  const palette = (color) => ({ palette: [{ color, population: 900 }, { color: "#101010", population: 100 }] });
  ampify.color = {
    playing: () => {
      need("player.read");
      return Promise.resolve(world.colours && palette(world.colours.playing));
    },
    fromArtwork: (url) => (url.includes(".mzstatic.com/") && world.colours ? Promise.resolve(palette(world.colours.catalog))
      : Promise.reject(new TypeError("color.fromArtwork takes an artwork address of Apple Music"))),
  };
  // Runs the timeouts set so far, as if their delay had passed.
  const runTimeouts = () => {
    for (const { fn } of world.timeouts.splice(0)) fn();
  };
  const emit = (event, next) => {
    world.state = next;
    for (const fn of world.handlers[event]) fn(structuredClone(next));
  };
  const tick = (ms) => {
    world.now += ms;
    for (const { fn } of world.intervals) fn();
  };
  return { world, context, emit, tick, storage, runTimeouts };
}

function runIn(source, context) {
  vm.runInNewContext(source, context, { filename: "main.js" });
}

const settle = () => new Promise((resolve) => setImmediate(resolve));
const song = (id, title, artist, album = "Album") => ({ id, title, artist, album, variantId: "", atmos: false, lossless: false });
const playing = (track, durationMs, positionMs = 0) => ({ playing: true, positionMs, durationMs, track });

// The searches discord-presence made, without its reads of Apple Music's web player (its page and script).
const searches = (world) => world.gets.filter((url) => !url.startsWith("https://music.apple.com/"));

// What the iTunes Search API answers for "Artist Title": a near miss first, then the track.
const itunes = (overrides = {}) => ({
  status: 200,
  text: JSON.stringify({
    results: [
      { trackName: "Title", artistName: "Someone Else", collectionName: "Album", trackId: 9 },
      {
        trackName: "Title (Remastered)", artistName: "Artist", collectionName: "Album", trackId: 42,
        artworkUrl100: "https://is1-ssl.mzstatic.com/image/thumb/a/100x100bb.jpg",
        trackViewUrl: "https://music.apple.com/us/album/album/1?i=42",
        artistViewUrl: "https://music.apple.com/us/artist/artist/7",
        collectionViewUrl: "https://music.apple.com/us/album/album/1",
        ...overrides,
      },
    ],
  }),
});

test("discord-presence prefers the exact title to a remix of the same album", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  const remix = { trackName: "Flame (Club Remix)", artistName: "Artist", collectionName: "Flame - Single", trackId: 5 };
  const original = { trackName: "Flame", artistName: "Artist", collectionName: "Other", trackId: 6 };
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [remix, original] }) });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Flame", "Artist", "Flame - Single"), 200_000));
  await settle();
  assert.deepEqual(fake.world.activities.at(-1).buttons.at(-1), { label: "Other platforms", url: "https://song.link/i/6" });
});

test("discord-presence does not take a longer title for the one playing", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  const other = { trackName: "Airbourne", artistName: "Artist", collectionName: "Album", trackId: 5 };
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [other] }) });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Air", "Artist"), 200_000));
  fake.runTimeouts();
  await settle();
  assert.ok(fake.world.activities.at(-1).buttons.every((button) => button.label !== "Other platforms"));
});

test("discord-presence leaves out a button whose link is too long for Discord", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "button-1": "YouTube Music", "button-2": "Spotify" } });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "é".repeat(120), "Artist"), 200_000));
  fake.runTimeouts();
  assert.deepEqual(fake.world.activities.at(-1).buttons, []);
});

test("discord-presence asks again for a track whose request was refused", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => {
    throw new RangeError("too many requests in flight");
  };
  runIn(source, fake.context);
  const track = song("1", "Title", "Artist");
  fake.emit("trackchange", playing(track, 200_000));
  await settle();
  fake.world.getAnswer = () => itunes();
  fake.world.now += 11 * 60 * 1000;
  fake.emit("statechange", playing(track, 200_000, 1_000));
  await settle();
  assert.equal(searches(fake.world).length, 1, "the refused request was the first one, the web player's page");
  assert.equal(fake.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg");
});

test("discord-presence shows what is playing as Listening, with the catalog's cover, links and buttons", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { clientId: "123456789012345678" } });
  fake.world.getAnswer = () => itunes();
  runIn(source, fake.context);
  assert.equal(fake.world.cleared, 1);  // nothing playing at start

  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000, 20_000));
  assert.equal(fake.world.activities.length, 0, "Discord waits a moment for the cover");

  await settle();
  assert.match(searches(fake.world)[0], /^https:\/\/itunes\.apple\.com\/search\?.*term=Artist%20Title/);
  assert.equal(fake.world.activities.length, 1, "the first status already has the cover");
  const shown = fake.world.activities.at(-1);
  assert.equal(shown.type, "listening");
  assert.equal(shown.statusDisplay, "state");
  assert.equal(shown.details, "Title");
  assert.equal(shown.state, "Artist");
  assert.equal(shown.largeText, "Album");
  assert.equal(shown.startMs, fake.world.now - 20_000);
  assert.equal(shown.endMs - shown.startMs, 200_000);
  assert.equal(shown.largeImage, "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg");
  assert.equal(shown.detailsUrl, "https://music.apple.com/us/album/album/1?i=42");
  assert.equal(shown.stateUrl, "https://music.apple.com/us/artist/artist/7");
  assert.equal(shown.largeUrl, "https://music.apple.com/us/album/album/1");
  assert.deepEqual(shown.buttons, [
    { label: "Play on Apple Music", url: "https://music.apple.com/us/album/album/1?i=42" },
    { label: "Other platforms", url: "https://song.link/i/42" },
  ]);

  fake.emit("statechange", { ...fake.world.state, playing: false });
  fake.runTimeouts();
  assert.equal(fake.world.cleared, 2);
  fake.world.stops.forEach((fn) => fn());
  assert.equal(fake.world.cleared, 3);
});

test("discord-presence shows the logo when the cover is slow to come, then the cover", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => itunes();
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  fake.runTimeouts();  // the search has not answered yet
  assert.equal(fake.world.activities.at(-1).largeImage, "ampify");
  await settle();
  assert.equal(fake.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg");
});

test("discord-presence asks the catalog once per track, even after a restart", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const first = serviceAmpify(manifest, { storage });
  first.world.getAnswer = () => itunes();
  runIn(source, first.context);
  first.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  first.emit("statechange", playing(song("1", "Title", "Artist"), 200_000, 5_000));
  await settle();
  assert.equal(searches(first.world).length, 1);

  const second = serviceAmpify(manifest, { storage });
  runIn(source, second.context);
  second.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  assert.equal(second.world.gets.length, 0);
  assert.equal(second.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg");
});

test("discord-presence shows a file of your own with its cover, shared for two weeks, and search buttons", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "button-2": "YouTube Music" } });
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/abc123def456ghi7.jpg\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo take", "My Band"), 200_000));
  await settle();
  fake.runTimeouts();
  const before = fake.world.activities.at(-1);
  assert.equal(before.largeImage, "ampify");  // the wait is over, the cover not on the web yet
  assert.deepEqual(before.buttons, [
    { label: "Play on Apple Music", url: "https://music.apple.com/search?term=My%20Band%20Demo%20take" },
    { label: "Find on YouTube Music", url: "https://music.youtube.com/search?q=My%20Band%20Demo%20take" },
  ]);

  await settle();
  assert.equal(fake.world.forms.length, 1);
  assert.equal(fake.world.forms[0].url, "https://envs.sh/");
  assert.deepEqual(fake.world.forms[0].fields, {
    file: { filename: "cover.jpg", type: "image/jpeg", base64: "/9j/AA==" }, secret: "",
  });
  const shown = fake.world.activities.at(-1);
  assert.equal(shown.largeImage, "https://envs.sh/abc123def456ghi7.jpg");
  assert.equal(shown.detailsUrl, undefined);

  // Two months later it is sent again, well before the host deletes it.
  fake.world.now += 61 * 24 * 3600 * 1000;
  fake.emit("statechange", playing(song("1", "Demo take", "My Band"), 200_000, 1000));
  await settle();
  fake.runTimeouts();
  await settle();
  assert.equal(fake.world.forms.length, 2);
});

// Issue #47: a concert recording imported as a file got the studio song's cover and links.
test("discord-presence gives a file of your own another song's cover only when title and album are the same", async () => {
  const { manifest, source } = load("discord-presence");
  const title = "How You Get The Girl";
  const live = title + " (The 1989 World Tour)";
  const studio = { trackName: title, artistName: "Taylor Swift", collectionName: "1989" };
  const shownFor = async (track, from) => {
    const fake = serviceAmpify(manifest);
    fake.world.getAnswer = () => itunes(studio);
    fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
    fake.world.formAnswer = { status: 200, text: "https://envs.sh/abc123def456ghi7.jpg\n" };
    runIn(source, fake.context);
    fake.emit("trackchange", { ...playing(track, 200_000), source: from });
    await settle();
    fake.runTimeouts();
    await settle();
    await settle();
    return fake.world.activities.at(-1);
  };
  const own = await shownFor(song("1", live, "Taylor Swift", "The 1989 World Tour (Live)"), "apple");
  assert.equal(own.largeImage, "https://envs.sh/abc123def456ghi7.jpg");
  assert.equal(own.detailsUrl, undefined);
  const ripped = await shownFor(song("1", title, "Taylor Swift", "1989"), "apple");
  assert.equal(ripped.detailsUrl, "https://music.apple.com/us/album/album/1?i=42");
  for (const [track, from] of [[{ ...song("1", live, "Taylor Swift"), catalogId: "42" }, "apple"], [song("1", live, "Taylor Swift"), "smtc"]]) {
    assert.equal((await shownFor(track, from)).detailsUrl, "https://music.apple.com/us/album/album/1?i=42", from);
  }
});

test("discord-presence asks the store of the user's country, not of the language", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { language: "en" });
  fake.context.Ampify.storefront = "ph";
  fake.world.getAnswer = webPlayer(maskOff);
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Mask Off", "Future", "FUTURE"), 200_000));
  await settle();
  assert.ok(fake.world.gets.some((url) => url.startsWith("https://amp-api.music.apple.com/v1/catalog/ph/search?")));
});

// "Hey Mama" as Apple's catalog lists it for the song on "Listen" (issue #47): "Listen Again" comes first.
test("discord-presence takes the cover of the album playing, not of another edition", async () => {
  const { manifest, source } = load("discord-presence");
  const entry = (id, albumName) => ({ id, attributes: { name: "Hey Mama", artistName: "David Guetta", albumName,
    url: "https://music.apple.com/us/album/x/1?i=" + id, artwork: { url: `https://is1-ssl.mzstatic.com/${id}/{w}x{h}bb.jpg` } } });
  const catalog = () => ({ status: 200, text: JSON.stringify({ results: { songs: { data: [
    entry("1", "Listen Again"), entry("2", "Listen"), entry("3", "Listen (Deluxe)"),
  ] } } }) });
  for (const [album, id] of [["Listen", 2], ["Listen Again", 1], ["Listen (Deluxe)", 3], ["", 1]]) {
    // Kept by an earlier version, with the other edition's cover.
    const storage = new Map([["lookups.2", { "1": { cover: "https://is1-ssl.mzstatic.com/old/600x600bb.jpg", song: "", artist: "", album: "", songId: "9" } }]]);
    const fake = serviceAmpify(manifest, { storage });
    fake.world.getAnswer = webPlayer(catalog);
    runIn(source, fake.context);
    fake.emit("trackchange", playing(song("1", "Hey Mama", "David Guetta", album), 200_000));
    for (let i = 0; i < 4; i++) await settle();
    assert.equal(fake.world.activities.at(-1).largeImage, `https://is1-ssl.mzstatic.com/${id}/600x600bb.jpg`, album);
  }
});

test("discord-presence sends a GIF to the hosts that can take it, and says why one failed", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "animated-covers": true } });
  fake.world.getAnswer = motionHost;
  fake.world.gifAnswer = () => ({ type: "image/gif", base64: "A".repeat(2 * 1024 * 1024) });  // 1.5 MB, x0.at takes 1 MB
  fake.world.formAnswer = { status: 0, text: "network: the request failed (code 12002)" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 12; i++) await settle();
  assert.deepEqual(fake.world.forms.map((form) => new URL(form.url).host), ["envs.sh", "pomf.lain.la", "litterbox.catbox.moe"]);
  assert.ok(fake.world.logs.some((line) => line.includes("envs.sh did not take the cover (network: the request failed (code 12002))")));

  const up = serviceAmpify(manifest, { config: { "animated-covers": true } });
  up.world.getAnswer = motionHost;
  up.world.formAnswer = (url) => (url.startsWith("https://pomf.lain.la/")
    ? { status: 200, text: JSON.stringify({ success: true, files: [{ url: "https://pomf2.lain.la/f/abc.gif" }] }) } : { status: 500, text: "" });
  runIn(source, up.context);
  up.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 12; i++) await settle();
  assert.equal(up.world.activities.at(-1).largeImage, "https://pomf2.lain.la/f/abc.gif");
});

test("discord-presence never sends your own file's cover to a host that keeps it for good", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/gif", base64: "R0lGODlh" };
  fake.world.formAnswer = { status: 503, text: "" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo", "Me", "Home"), 200_000));
  await settle();
  fake.runTimeouts();
  for (let i = 0; i < 12; i++) await settle();
  assert.deepEqual(fake.world.forms.map((form) => new URL(form.url).host), ["envs.sh", "x0.at", "litterbox.catbox.moe"]);
});

test("discord-presence tries the next host when one is down, and sends again sooner", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/png", base64: "iVBORw==" };
  fake.world.formAnswer = (url) => (url.startsWith("https://litterbox.")
    ? { status: 200, text: "https://litter.catbox.moe/xyz.png" }
    : { status: 500, text: "<!doctype html>" });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo take", "My Band"), 200_000));
  await settle();
  fake.runTimeouts();
  await settle();
  assert.deepEqual(fake.world.forms.map((form) => new URL(form.url).host), ["envs.sh", "x0.at", "litterbox.catbox.moe"]);
  assert.deepEqual(fake.world.forms[2].fields, {
    reqtype: "fileupload", time: "72h",
    fileToUpload: { filename: "cover.png", type: "image/png", base64: "iVBORw==" },
  });
  assert.equal(fake.world.activities.at(-1).largeImage, "https://litter.catbox.moe/xyz.png");  // any subdomain of the host

  fake.world.now += 25 * 3600 * 1000;  // the last host drops some before their 3 days
  fake.emit("statechange", playing(song("1", "Demo take", "My Band"), 200_000, 1000));
  await settle();
  fake.runTimeouts();
  await settle();
  assert.equal(fake.world.forms.length, 6);
});

test("discord-presence finds on Deezer an explicit song Apple's search leaves out, with its cover and song.link", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  const deezer = [
    { id: 1, title: "Mask Off (Karaoke)", artist: { name: "Karaoke Band" }, album: { title: "Hits", cover_xl: "https://cdn-images.dzcdn.net/images/cover/a/1000x1000.jpg" } },
    { id: 142337683, title: "Mask Off", artist: { name: "Future" }, album: { title: "FUTURE", cover_xl: "https://cdn-images.dzcdn.net/images/cover/b/1000x1000.jpg" } },
  ];
  fake.world.getAnswer = (url) => (url.startsWith("https://api.deezer.com/")
    ? { status: 200, text: JSON.stringify({ data: deezer }) }
    : { status: 200, text: JSON.stringify({ results: [] }) });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Mask Off", "Future", "FUTURE"), 200_000));
  await settle();
  assert.deepEqual(searches(fake.world).map((url) => new URL(url).host), ["itunes.apple.com", "api.deezer.com"]);
  assert.match(searches(fake.world)[1], /\?limit=25&q=Future%20Mask%20Off$/);
  const shown = fake.world.activities.at(-1);
  assert.equal(shown.largeImage, "https://cdn-images.dzcdn.net/images/cover/b/1000x1000.jpg");
  assert.equal(shown.detailsUrl, "https://music.apple.com/search?term=Future%20Mask%20Off");
  assert.deepEqual(shown.buttons, [
    { label: "Play on Apple Music", url: "https://music.apple.com/search?term=Future%20Mask%20Off" },
    { label: "Other platforms", url: "https://song.link/d/142337683" },
  ]);
  assert.equal(fake.world.forms.length, 0);  // found: nothing is uploaded
});

test("discord-presence asks Deezer again later when it refuses with its quota error", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "share-covers": false } });
  fake.world.getAnswer = (url) => (url.startsWith("https://api.deezer.com/")
    ? { status: 200, text: JSON.stringify({ error: { type: "Exception", message: "Quota limit exceeded", code: 4 } }) }
    : { status: 200, text: JSON.stringify({ results: [] }) });
  runIn(source, fake.context);
  const track = song("1", "Mask Off", "Future");
  fake.emit("trackchange", playing(track, 200_000));
  await settle();
  fake.world.now += 11 * 60 * 1000;  // a refusal is asked again after a few minutes, not the next day
  fake.emit("statechange", playing(track, 200_000, 1_000));
  await settle();
  assert.equal(searches(fake.world).length, 4);
});

// Apple Music's web player as discord-presence reads it: a page naming its script, the script with the token, and the
// catalog's answer for "Future Mask Off" (an explicit song, which the iTunes search leaves out).
const TOKEN = "eyJhbGciOiJFUzI1NiJ9.eyJpc3MiOiJBTVBXZWJQbGF5In0.c2ln";
const webPlayer = (catalog) => (url) => {
  if (url === "https://music.apple.com/us/search") return { status: 200, text: '<script src="/assets/index~ab12.js"></script>' };
  if (url === "https://music.apple.com/assets/index~ab12.js") return { status: 200, text: `const t="${TOKEN}";` };
  if (url.startsWith("https://amp-api.music.apple.com/")) return catalog();
  return { status: 200, text: JSON.stringify({ results: [] }) };
};
const maskOff = () => ({
  status: 200,
  text: JSON.stringify({ results: { songs: { data: [
    { id: "9", attributes: { name: "Mask Off (Marshmello Remix)", artistName: "Future", albumName: "Mask Off - Single", url: "https://music.apple.com/fr/album/x/1?i=9", artwork: { url: "https://is1-ssl.mzstatic.com/r/{w}x{h}bb.jpg" } } },
    { id: "1253106000", attributes: { name: "Mask Off", artistName: "Future", albumName: "FUTURE", url: "https://music.apple.com/fr/album/mask-off/1253105919?i=1253106000", artwork: { url: "https://is1-ssl.mzstatic.com/a/{w}x{h}bb.jpg" } },
      relationships: { artists: { data: [{ attributes: { url: "https://music.apple.com/fr/artist/future/128050210" } }] } } },
  ] } } }),
});

test("discord-presence finds an explicit song in Apple Music's catalog with the web player's token", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { language: "fr" });
  fake.world.getAnswer = webPlayer(maskOff);
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Mask Off", "Future", "FUTURE"), 200_000));
  await settle();
  const asked = fake.world.gets.findIndex((url) => url.startsWith("https://amp-api.music.apple.com/"));
  assert.match(fake.world.gets[asked], /\/v1\/catalog\/fr\/search\?types=songs&.*term=Future%20Mask%20Off$/);
  assert.deepEqual({ ...fake.world.getHeaders[asked] }, { Authorization: "Bearer " + TOKEN, Origin: "https://music.apple.com" });
  assert.equal(searches(fake.world).length, 1, "neither the iTunes search nor Deezer is asked");
  const shown = fake.world.activities.at(-1);
  assert.equal(shown.largeImage, "https://is1-ssl.mzstatic.com/a/600x600bb.jpg");
  assert.equal(shown.detailsUrl, "https://music.apple.com/fr/album/mask-off/1253105919?i=1253106000");
  assert.equal(shown.stateUrl, "https://music.apple.com/fr/artist/future/128050210");
  assert.equal(shown.largeUrl, "https://music.apple.com/fr/album/mask-off/1253105919");
  assert.equal(shown.buttons.at(-1).url, "https://song.link/i/1253106000");
});

// An album with a motion artwork, as Apple's catalog and video host answer: the master playlist lists H.264 and HEVC
// variants, and each variant's playlist names one fragmented MP4 file, relative to it.
const MOTION = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic116/v4/7d/P1_default.m3u8";
const VARIANT_360 = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic116/v4/7e/P1_video_sdr_360x360.m3u8";
const utopia = () => ({
  status: 200,
  text: JSON.stringify({ results: { songs: { data: [
    { id: "1699712651", attributes: { name: "FE!N", artistName: "Travis Scott", albumName: "UTOPIA", url: "https://music.apple.com/us/album/fe-n/1699712635?i=1699712651", artwork: { url: "https://is1-ssl.mzstatic.com/u/{w}x{h}bb.jpg" } },
      relationships: { albums: { data: [{ id: "1699712635", attributes: { editorialVideo: { motionDetailSquare: { video: MOTION } } } }] } } },
  ] } } }),
});
const motionHost = (url) => {
  if (url === MOTION) {
    return { status: 200, text: [
      "#EXTM3U",
      '#EXT-X-STREAM-INF:BANDWIDTH=1987477,CODECS="avc1.64001f",RESOLUTION=768x768',
      "https://mvod.itunes.apple.com/itunes-assets/HLSMusic126/v4/a9/P1_video_sdr_768x768.m3u8",
      '#EXT-X-STREAM-INF:BANDWIDTH=1455343,CODECS="hvc1.2.20000000.L123.B0",RESOLUTION=180x180',
      "https://mvod.itunes.apple.com/itunes-assets/HLSMusic126/v4/be/P1_video_hevc_180x180.m3u8",
      '#EXT-X-STREAM-INF:BANDWIDTH=273236,CODECS="avc1.64001f",RESOLUTION=360x360',
      VARIANT_360,
    ].join("\n") };
  }
  if (url === VARIANT_360) {
    return { status: 200, text: '#EXTM3U\n#EXT-X-MAP:URI="P1_video_sdr_360x360-.mp4",BYTERANGE="897@0"\n#EXTINF:2.92000,\nP1_video_sdr_360x360-.mp4\n' };
  }
  return webPlayer(utopia)(url);
};

test("discord-presence shows the album's motion artwork as a GIF made on this PC, once per album", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "animated-covers": true } });
  fake.world.getAnswer = motionHost;
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/gif0123456789abcd.gif\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 6; i++) await settle();
  const asked = fake.world.gets.find((url) => url.startsWith("https://amp-api.music.apple.com/"));
  assert.match(asked, /include\[songs\]=artists,albums&fields\[albums\]=editorialVideo&extend\[albums\]=editorialVideo/);
  // The smallest H.264 variant of at least 200 pixels, its file read whole.
  assert.deepEqual(fake.world.gifs, [{
    url: "https://mvod.itunes.apple.com/itunes-assets/HLSMusic116/v4/7e/P1_video_sdr_360x360-.mp4",
    options: { side: 200, fps: 15, seconds: 20 },
  }]);
  assert.deepEqual(fake.world.forms[0].fields, {
    file: { filename: "cover.gif", type: "image/gif", base64: "R0lGODlh" }, secret: "",
  });
  assert.equal(fake.world.activities.at(-1).largeImage, "https://envs.sh/gif0123456789abcd.gif");

  // Another song of the album: the same GIF, not made again.
  fake.emit("trackchange", playing(song("2", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(fake.world.gifs.length, 1);
  assert.equal(fake.world.activities.at(-1).largeImage, "https://envs.sh/gif0123456789abcd.gif");
});

const GIF = "https://envs.sh/gif0123456789abcd.gif";
const STILL = "https://is1-ssl.mzstatic.com/u/600x600bb.jpg";
const animatedStorage = (now) => new Map([
  ["lookups.5", { "1": { cover: STILL, song: "", artist: "", album: "", songId: "1699712651", motion: MOTION } }],
  ["animations.3", { [MOTION]: { cover: GIF, keptUntil: now + 24 * 3600 * 1000 } }],
]);

test("discord-presence sends an animated cover again, to the next host, when its host is down", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, config: { "animated-covers": true } });
  for (const [key, value] of animatedStorage(fake.world.now)) storage.set(key, value);
  fake.world.getAnswer = motionHost;
  fake.world.hostAnswer = { status: 503 };
  const sent = "https://litter.catbox.moe/abc123.gif";
  fake.world.formAnswer = (url) => (url.startsWith("https://litterbox.") ? { status: 200, text: sent }
    : url.startsWith("https://envs.sh/") ? { status: 200, text: GIF } : { status: 0, text: "" });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 10; i++) await settle();
  const shown = fake.world.activities.map((activity) => activity.largeImage);
  assert.ok(!shown.includes(GIF), "a link that does not answer never reaches Discord");
  assert.equal(shown[0], STILL);
  assert.equal(shown.at(-1), sent);
});

test("discord-presence keeps the still cover while no host works, without asking at every change", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, config: { "animated-covers": true } });
  for (const [key, value] of animatedStorage(fake.world.now)) storage.set(key, value);
  fake.world.getAnswer = motionHost;
  fake.world.hostAnswer = { status: 503 };
  fake.world.formAnswer = { status: 503, text: "" };
  runIn(source, fake.context);
  for (let position = 0; position < 3; position++) {
    fake.emit("statechange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000, position * 1000));
    for (let i = 0; i < 10; i++) await settle();
  }
  assert.equal(fake.world.activities.at(-1).largeImage, STILL);
  assert.equal(fake.world.checks.length, 1);
  assert.equal(fake.world.gifs.length, 1);
});

test("discord-presence shows a kept animated cover once its link answered, and checks it once an hour", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, config: { "animated-covers": true } });
  for (const [key, value] of animatedStorage(fake.world.now)) storage.set(key, value);
  runIn(source, fake.context);
  const play = async (positionMs) => {
    fake.emit("statechange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000, positionMs));
    await settle();
  };
  await play(0);
  await play(1000);
  assert.equal(fake.world.checks.length, 1);
  fake.world.now += 61 * 60 * 1000;
  await play(2000);
  assert.equal(fake.world.checks.length, 2);
  assert.deepEqual([...new Set(fake.world.activities.map((activity) => activity.largeImage))], [GIF]);
});

// Issue #47: the album has two versions of the same names, and the search gives the clean one first.
const DROP_DEAD = "1889992113";
const dropDead = (url) => {
  const entry = (id, album) => ({ id, attributes: { name: "drop dead", artistName: "Olivia Rodrigo", albumName: "GUTS",
    url: `https://music.apple.com/ph/album/drop-dead/${album}?i=${id}`, artwork: { url: `https://is1-ssl.mzstatic.com/${id}/{w}x{h}bb.jpg` } } });
  if (url.includes(`/songs/${DROP_DEAD}?`)) return { status: 200, text: JSON.stringify({ data: [entry(DROP_DEAD, "2")] }) };
  if (url.includes("/songs/")) return { status: 404, text: "" };
  return { status: 200, text: JSON.stringify({ results: { songs: { data: [entry("6779097526", "1"), entry(DROP_DEAD, "2")] } } }) };
};
const fromApple = (track, durationMs = 200_000, positionMs = 0) => ({ ...playing(track, durationMs, positionMs), source: "apple" });
const turns = async (fake, count = 8) => {
  for (let i = 0; i < count; i++) {
    await settle();
    fake.runTimeouts();
  }
  await settle();
};

test("discord-presence runs beside Apple's player, which knows the song's version, its length and your files", () => {
  assert.deepEqual(load("discord-presence").manifest.processes, ["ui"]);
});

test("discord-presence takes the very version playing, found by its catalog id", async () => {
  const { manifest, source } = load("discord-presence");
  const shownFor = async (catalogId) => {
    const fake = serviceAmpify(manifest);
    let asked = [];
    fake.world.getAnswer = (url) => (url.startsWith("https://amp-api.") ? (asked.push(url), dropDead(url)) : webPlayer(null)(url));
    runIn(source, fake.context);
    fake.emit("trackchange", fromApple({ ...song("1", "drop dead", "Olivia Rodrigo", "GUTS"), catalogId }));
    for (let i = 0; i < 6; i++) await settle();
    return { url: fake.world.activities.at(-1).largeUrl, asked: asked.length };
  };
  assert.deepEqual(await shownFor(DROP_DEAD), { url: "https://music.apple.com/ph/album/drop-dead/2", asked: 1 });
  // An id this country's store does not have: found by its names.
  assert.deepEqual(await shownFor("5"), { url: "https://music.apple.com/ph/album/drop-dead/1", asked: 2 });
});

test("discord-presence keeps two versions of one song apart", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = (url) => (url.startsWith("https://amp-api.") ? dropDead(url) : webPlayer(null)(url));
  runIn(source, fake.context);
  const links = [];
  for (const catalogId of ["5", DROP_DEAD]) {
    fake.emit("trackchange", fromApple({ ...song("1", "drop dead", "Olivia Rodrigo", "GUTS"), catalogId }));
    for (let i = 0; i < 6; i++) await settle();
    links.push(fake.world.activities.at(-1).largeUrl);
  }
  assert.deepEqual(links, ["https://music.apple.com/ph/album/drop-dead/1", "https://music.apple.com/ph/album/drop-dead/2"]);
});

// Discord takes one update every 4 seconds: one sent too early, or for nothing, holds back the next.
test("discord-presence waits for a new song's length, and tells Discord nothing it already shows", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "show-cover": false } });
  fake.world.getAnswer = () => itunes();
  runIn(source, fake.context);
  const track = song("1", "Title", "Artist");
  fake.emit("trackchange", fromApple(track, 0));
  await settle();
  assert.equal(fake.world.activities.length, 0, "the length is not known yet");
  fake.emit("statechange", fromApple(track, 200_000));
  assert.equal(fake.world.activities.length, 1);
  fake.world.now += 1000;
  fake.emit("trackchange", fromApple(track, 201_000, 900));  // its lossless version, a second later
  assert.equal(fake.world.activities.length, 1);
  fake.emit("statechange", fromApple(track, 201_000, 90_000));
  assert.equal(fake.world.activities.length, 2, "a seek moves the progress bar");
  fake.emit("statechange", { ...fromApple(track, 201_000, 90_000), playing: false });
  fake.runTimeouts();
  fake.emit("statechange", fromApple(track, 201_000, 90_000));
  assert.equal(fake.world.activities.length, 3, "shown again after a pause");

  const radio = song("2", "Radio", "Apple Music 1");
  fake.emit("trackchange", fromApple(radio, 0));
  await turns(fake);
  assert.equal(fake.world.activities.at(-1).details, "Radio", "a live stream has no length: shown after a moment");
});

test("discord-presence keeps the status through the moment without a song when another album starts", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "show-cover": false } });
  fake.world.getAnswer = () => itunes();
  runIn(source, fake.context);
  fake.emit("trackchange", fromApple(song("1", "Title", "Artist")));
  const before = fake.world.cleared;
  fake.emit("trackchange", { ...fromApple(null, 0), playing: true });
  fake.emit("trackchange", fromApple(song("2", "Other", "Artist")));
  await turns(fake);
  assert.equal(fake.world.cleared, before, "clearing would hold the next song back 4 seconds");
  assert.equal(fake.world.activities.at(-1).details, "Other");
  fake.emit("statechange", { ...fromApple(song("2", "Other", "Artist")), playing: false });
  await turns(fake);
  assert.equal(fake.world.cleared, before + 1, "a pause takes it off");
});

test("discord-presence finds a song on the radio by its names: without a length, it is not a file of yours", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => itunes();
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  fake.world.colours = { playing: "#c02020", catalog: "#2040c0" };
  runIn(source, fake.context);
  fake.emit("trackchange", fromApple({ ...song("1", "Title", "Artist"), album: "" }, 0));
  await turns(fake);
  assert.equal(fake.world.activities.at(-1).largeUrl, "https://music.apple.com/us/album/album/1");
  assert.equal(fake.world.forms.length, 0, "the station's picture goes nowhere");
});

const BLUE = "#2040c0", RED = "#c02020";
const MINE = "https://envs.sh/mine0123456789ab.jpg";
const backToYou = (catalogId = "42") => ({ ...song("1", "Title", "Artist"), catalogId });

test("discord-presence shows the cover you set for a song of the catalog, and the catalog's once you take it off", async () => {
  const { manifest, source } = load("discord-presence");
  const catalogs = "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg";
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => itunes();
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  fake.world.formAnswer = { status: 200, text: MINE };
  fake.world.colours = { playing: BLUE, catalog: BLUE };
  runIn(source, fake.context);
  const play = async (track) => {
    fake.emit("trackchange", fromApple(track));
    const first = fake.world.activities.at(-1)?.largeImage;
    await turns(fake);
    return [first, fake.world.activities.at(-1).largeImage];
  };
  const other = song("2", "Other", "Someone");
  assert.equal((await play(backToYou()))[1], catalogs);
  assert.equal(fake.world.forms.length, 0, "the catalog's own cover goes nowhere");

  await play(other);
  fake.world.forms.length = 0;
  fake.world.colours = { playing: RED, catalog: BLUE };
  assert.equal((await play(backToYou()))[1], MINE);
  assert.equal(fake.world.forms.length, 1);
  assert.equal(fake.world.activities.at(-1).detailsUrl, "https://music.apple.com/us/album/album/1?i=42", "the links stay");
  assert.ok(!fake.world.forms.some((form) => form.url.includes("pomf")), "never to a host that keeps it for good");

  await play(other);
  fake.world.forms.length = 0;
  assert.deepEqual(await play(backToYou()), [MINE, MINE], "kept: shown at once");
  assert.equal(fake.world.forms.length, 0);

  await play(other);
  fake.world.now += 25 * 3600 * 1000;  // the iTunes search's finds are asked again the next day
  assert.equal((await play(backToYou()))[1], MINE);
  assert.equal(fake.world.forms.length, 0, "the cover outlives the new lookup");

  await play(other);
  fake.world.colours = { playing: BLUE, catalog: BLUE };
  assert.equal((await play(backToYou()))[1], catalogs);
});

test("discord-presence leaves your covers on your PC when they are not to go online", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "share-covers": false } });
  fake.world.getAnswer = () => itunes();
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  fake.world.colours = { playing: RED, catalog: BLUE };
  runIn(source, fake.context);
  fake.emit("trackchange", fromApple(backToYou()));
  await turns(fake);
  assert.equal(fake.world.forms.length, 0);
  assert.equal(fake.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg");
});

test("discord-presence shows a file's own cover, even where the catalog has the same song", async () => {
  const { manifest, source } = load("discord-presence");
  for (const [colour, shown] of [[RED, MINE], [BLUE, "https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg"]]) {
    const fake = serviceAmpify(manifest);
    fake.world.getAnswer = () => itunes({ trackName: "Title" });
    fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
    fake.world.formAnswer = { status: 200, text: MINE };
    fake.world.colours = { playing: colour, catalog: BLUE };
    runIn(source, fake.context);
    fake.emit("trackchange", fromApple(song("1", "Title", "Artist")));
    await turns(fake);
    assert.equal(fake.world.activities.at(-1).largeImage, shown);
  }
});

test("discord-presence sends a file's cover again once it was changed", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  let count = 0;
  fake.world.formAnswer = () => ({ status: 200, text: `https://envs.sh/take${++count}.jpg` });
  fake.world.colours = { playing: RED, catalog: BLUE };
  runIn(source, fake.context);
  const play = async (id) => {
    fake.emit("trackchange", fromApple(song(id, "Demo " + id, "My Band")));
    await turns(fake);
    return fake.world.activities.at(-1).largeImage;
  };
  assert.equal(await play("1"), "https://envs.sh/take1.jpg");
  await play("2");
  assert.equal(await play("1"), "https://envs.sh/take1.jpg", "the same cover is not sent twice");
  await play("2");
  fake.world.colours.playing = BLUE;
  assert.equal(await play("1"), "https://envs.sh/take3.jpg");
});

// A file of the user's, as kept once its cover is on the web.
const mine = (cover) => ({ mine: { cover, keptUntil: Number.MAX_SAFE_INTEGER }, keptUntil: Number.MAX_SAFE_INTEGER });

test("discord-presence sends your own file's cover again when its link no longer answers", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map([["lookups.5", { "1": mine("https://envs.sh/old.jpg") }]]);
  const fake = serviceAmpify(manifest, { storage });
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  fake.world.hostAnswer = { status: 404 };
  fake.world.formAnswer = (url) => (url.startsWith("https://litterbox.")
    ? { status: 200, text: "https://litter.catbox.moe/new.jpg" } : { status: 503, text: "" });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo take", "My Band"), 200_000));
  for (let i = 0; i < 6; i++) {
    await settle();
    fake.runTimeouts();
  }
  await settle();
  const shown = fake.world.activities.map((activity) => activity.largeImage);
  assert.ok(!shown.includes("https://envs.sh/old.jpg"));
  assert.equal(shown.at(-1), "https://litter.catbox.moe/new.jpg");
});

test("discord-presence shows a kept cover whose link could not be asked for, and asks again ten minutes later", async () => {
  const { manifest, source } = load("discord-presence");
  const kept = "https://envs.sh/kept.jpg";
  const storage = new Map([["lookups.5", { "1": mine(kept) }]]);
  const fake = serviceAmpify(manifest, { storage });
  fake.world.hostAnswer = () => { throw new Error("too many requests at once"); };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo take", "My Band"), 200_000));
  await settle();
  assert.equal(fake.world.activities.at(-1).largeImage, kept);
  assert.equal(fake.world.checks.length, 1);
  fake.world.now += 11 * 60 * 1000;
  fake.emit("statechange", playing(song("1", "Demo take", "My Band"), 200_000, 1000));
  await settle();
  assert.equal(fake.world.checks.length, 2);
});

test("discord-presence makes a lighter GIF when a busy video's would be too big, and stops at another failure", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "animated-covers": true } });
  fake.world.getAnswer = motionHost;
  fake.world.gifAnswer = (options) => {
    if (options.side > 160) throw new Error("http.gifFromVideo: the GIF would be over 3 MB: a smaller side, fewer frames a second or fewer seconds");
    return { type: "image/gif", base64: "R0lGODlh" };
  };
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/gif0123456789abcd.gif\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 10; i++) await settle();
  assert.deepEqual(fake.world.gifs.map((gif) => gif.options), [
    { side: 200, fps: 15, seconds: 20 }, { side: 200, fps: 10, seconds: 20 }, { side: 160, fps: 8, seconds: 20 },
  ]);
  assert.equal(fake.world.activities.at(-1).largeImage, "https://envs.sh/gif0123456789abcd.gif");

  const broken = serviceAmpify(manifest, { config: { "animated-covers": true } });
  broken.world.getAnswer = motionHost;
  broken.world.gifAnswer = () => { throw new Error("http.gifFromVideo: the video could not be read"); };
  runIn(source, broken.context);
  broken.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 10; i++) await settle();
  assert.equal(broken.world.gifs.length, 1);
  assert.equal(broken.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/u/600x600bb.jpg");
});

test("discord-presence downloads a video that is too big once, and asks again the next day", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, webp: true, config: { "animated-covers": true } });
  fake.world.getAnswer = motionHost;
  fake.world.webpAnswer = () => { throw new Error("http.webpFromVideo: the video is over 8 MB"); };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 10; i++) await settle();
  assert.equal(fake.world.webps.length, 1);
  assert.ok(storage.get("animations.4")[MOTION].keptUntil > fake.world.now + 23 * 3600 * 1000);
});

test("discord-presence makes the motion artwork a WebP where Ampify can, lighter when it is too big", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, webp: true, config: { "animated-covers": true } });
  for (const [key, value] of animatedStorage(fake.world.now)) storage.set(key, value);  // a GIF kept by the version before
  fake.world.getAnswer = motionHost;
  fake.world.webpAnswer = (options) => {
    if (options.side > 160) throw new Error("http.webpFromVideo: the image would be over 3 MB: a smaller side");
    return { type: "image/webp", base64: "UklGRg==" };
  };
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/webp0123456789abc.webp\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 10; i++) await settle();
  // The whole loop at the video's own pace: neither fps nor seconds is given.
  assert.deepEqual(fake.world.webps.map((image) => image.options), [{ side: 200, quality: 85 }, { side: 160, quality: 80 }]);
  assert.equal(fake.world.gifs.length, 0);
  assert.deepEqual(fake.world.forms[0].fields.file, { filename: "cover.webp", type: "image/webp", base64: "UklGRg==" });
  assert.equal(fake.world.activities.at(-1).largeImage, "https://envs.sh/webp0123456789abc.webp");
  assert.ok(!storage.has("animations.3"));
  assert.equal(storage.get("animations.4")[MOTION].cover, "https://envs.sh/webp0123456789abc.webp");
});

test("discord-presence makes a WebP the first host can take, and keeps its link for as long as the host does", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, webp: true, config: { "animated-covers": true } });
  const megabytes = (count) => "A".repeat(Math.round(count * 1024 * 1024 * 4 / 3));
  fake.world.getAnswer = motionHost;
  fake.world.webpAnswer = ({ quality }) => ({ type: "image/webp", base64: megabytes(quality > 65 ? 2.4 : 1.9) });
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/webp0123456789abc.webp\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 12; i++) await settle();
  assert.deepEqual(fake.world.webps.map((image) => image.options.quality), [85, 80, 65]);
  assert.deepEqual(fake.world.forms.map((form) => new URL(form.url).host), ["envs.sh"]);
  assert.equal(fake.world.activities.at(-1).largeImage, "https://envs.sh/webp0123456789abc.webp");
  const days = (storage.get("animations.4")[MOTION].keptUntil - fake.world.now) / (24 * 3600 * 1000);
  assert.ok(days > 3 && days < 4, `${days} days`);  // a file of nearly 2 MB is deleted after 4 days
});

test("discord-presence keeps the heavy WebP for another host when the lighter one fails", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { storage: new Map(), webp: true, config: { "animated-covers": true } });
  const heavy = "A".repeat(Math.round(2.4 * 1024 * 1024 * 4 / 3));
  fake.world.getAnswer = motionHost;
  fake.world.webpAnswer = ({ side }) => {
    if (side < 200) throw new Error("http.webpFromVideo: network");
    return { type: "image/webp", base64: heavy };
  };
  fake.world.formAnswer = { status: 200, text: JSON.stringify({ files: [{ url: "https://pomf2.lain.la/f/heavy.webp" }] }) };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 12; i++) await settle();
  assert.equal(fake.world.activities.at(-1).largeImage, "https://pomf2.lain.la/f/heavy.webp");
});

test("discord-presence makes again the covers of versions that counted on their links for 60 days", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { storage: new Map(), webp: true, config: { "animated-covers": true } });
  const { storage } = fake;
  const [[, found]] = animatedStorage(fake.world.now);
  storage.set("lookups.4", found);
  storage.set("animations.2", { [MOTION]: { cover: "https://envs.sh/dead.webp", keptUntil: fake.world.now + 57 * 24 * 3600 * 1000 } });
  fake.world.getAnswer = motionHost;
  fake.world.webpAnswer = () => ({ type: "image/webp", base64: "UklGRg==" });
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/webp0123456789abc.webp\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 12; i++) await settle();
  assert.equal(fake.world.activities.at(-1).largeImage, "https://envs.sh/webp0123456789abc.webp");
  assert.ok(!storage.has("lookups.4") && !storage.has("animations.2"));
});

test("discord-presence asks again for a track found before animated covers were on, and shows its album's", async () => {
  const { manifest, source } = load("discord-presence");
  // Found by an Ampify of before (or by the iTunes search): no motion artwork field, kept with no end.
  const storage = new Map([["lookups.5", { "1": {
    cover: "https://is1-ssl.mzstatic.com/u/600x600bb.jpg", song: "https://music.apple.com/us/album/fe-n/1699712635?i=1699712651",
    artist: "", album: "https://music.apple.com/us/album/fe-n/1699712635", songId: "1699712651",
  } }]]);
  const off = serviceAmpify(manifest, { storage });
  off.world.getAnswer = motionHost;
  runIn(source, off.context);
  off.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(off.world.gets.length, 0, "animated covers off: the kept entry is enough");

  const on = serviceAmpify(manifest, { storage, config: { "animated-covers": true } });
  on.world.getAnswer = motionHost;
  on.world.formAnswer = { status: 200, text: "https://envs.sh/gif0123456789abcd.gif\n" };
  runIn(source, on.context);
  on.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 8; i++) await settle();
  assert.equal(on.world.gets.filter((url) => url.startsWith("https://amp-api.music.apple.com/")).length, 1);
  assert.equal(on.world.activities.at(-1).largeImage, "https://envs.sh/gif0123456789abcd.gif");

  // Looked up again once only: the new entry has the field.
  on.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 4; i++) await settle();
  assert.equal(on.world.gets.filter((url) => url.startsWith("https://amp-api.music.apple.com/")).length, 1);
});

test("discord-presence asks the iTunes search's finds again the next day, for the catalog's motion artwork", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage, config: { "animated-covers": true } });
  fake.world.getAnswer = () => itunes();
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  for (let i = 0; i < 4; i++) await settle();
  const kept = storage.get("lookups.5")["1"];
  assert.equal(kept.songId, 42);
  assert.equal(kept.keptUntil, fake.world.now + 24 * 3600 * 1000);  // the fake clock stands still
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  for (let i = 0; i < 4; i++) await settle();
  assert.equal(searches(fake.world).length, 1, "not asked again within the day");
});

test("discord-presence reads a variant listed with its sound first, and files named from the host's root", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "animated-covers": true } });
  const variant = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic126/v4/c3/P1_video_sdr_240x240.m3u8";
  fake.world.getAnswer = (url) => {
    if (url === MOTION) {
      return { status: 200, text: '#EXTM3U\n#EXT-X-STREAM-INF:CODECS="mp4a.40.2,avc1.64001f",RESOLUTION=240x240\n/itunes-assets/HLSMusic126/v4/c3/P1_video_sdr_240x240.m3u8\n' };
    }
    if (url === variant) return { status: 200, text: '#EXTM3U\n#EXT-X-MAP:URI="/itunes-assets/HLSMusic126/v4/c3/P1-.mp4"\n' };
    return motionHost(url);
  };
  fake.world.formAnswer = { status: 200, text: "https://envs.sh/gif0123456789abcd.gif\n" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 6; i++) await settle();
  assert.deepEqual(fake.world.gifs.map((gif) => gif.url), ["https://mvod.itunes.apple.com/itunes-assets/HLSMusic126/v4/c3/P1-.mp4"]);
});

test("discord-presence keeps the still cover when animated covers are off, or the GIF cannot be made", async () => {
  const { manifest, source } = load("discord-presence");
  const off = serviceAmpify(manifest);
  off.world.getAnswer = motionHost;
  runIn(source, off.context);
  off.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(off.world.gets.filter((url) => url.startsWith("https://mvod.itunes.apple.com/")).length, 0);
  assert.equal(off.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/u/600x600bb.jpg");

  const failing = serviceAmpify(manifest, { config: { "animated-covers": true } });
  failing.world.getAnswer = (url) => (url === VARIANT_360 ? { status: 404, text: "" } : motionHost(url));
  runIn(source, failing.context);
  failing.emit("trackchange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000));
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(failing.world.gifs.length, 0);
  assert.equal(failing.world.activities.at(-1).largeImage, "https://is1-ssl.mzstatic.com/u/600x600bb.jpg");
  failing.emit("statechange", playing(song("1", "FE!N", "Travis Scott", "UTOPIA"), 200_000, 1_000));
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(failing.world.gets.filter((url) => url === MOTION).length, 1, "not asked again at once");
});

test("discord-presence keeps the web player's token, and reads it again once the catalog refuses it", async () => {
  const { manifest, source } = load("discord-presence");
  const storage = new Map();
  const fake = serviceAmpify(manifest, { storage });
  let refused = false;
  fake.world.getAnswer = webPlayer(() => (refused ? { status: 401, text: "" } : maskOff()));
  runIn(source, fake.context);
  const pageReads = () => fake.world.gets.filter((url) => url === "https://music.apple.com/us/search").length;
  fake.emit("trackchange", playing(song("1", "Mask Off", "Future"), 200_000));
  await settle();
  fake.emit("trackchange", playing(song("2", "Mask Off", "Future"), 200_000));
  await settle();
  assert.equal(pageReads(), 1, "the token is kept");

  refused = true;  // a week old, or revoked: refused, dropped, and read again for the next song
  fake.emit("trackchange", playing(song("3", "Mask Off", "Future"), 200_000));
  await settle();
  fake.emit("trackchange", playing(song("4", "Mask Off", "Future"), 200_000));
  await settle();
  assert.equal(pageReads(), 2);
  // The fresh token refused too (an Ampify that cannot send headers): not read again for every song.
  fake.emit("trackchange", playing(song("5", "Mask Off", "Future"), 200_000));
  await settle();
  assert.equal(pageReads(), 2);
  assert.equal(searches(fake.world).filter((url) => url.startsWith("https://itunes.apple.com/")).length, 3);
});

test("discord-presence keeps covers to itself when sharing is off", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { config: { "share-covers": false } });
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo take", "My Band"), 200_000));
  await settle();
  fake.runTimeouts();
  await settle();
  assert.equal(fake.world.forms.length, 0);
  assert.equal(fake.world.activities.at(-1).largeImage, "ampify");
});

test("discord-presence does not share the cover of a track that already changed", async () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest);
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [] }) });
  fake.world.artwork = { type: "image/jpeg", base64: "/9j/AA==" };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Demo take", "My Band"), 200_000));
  await settle();
  fake.world.state = playing(song("2", "Other", "My Band"), 200_000);
  fake.runTimeouts();
  await settle();
  assert.equal(fake.world.forms.length, 0);
});

test("discord-presence follows the card: status line, cover, album, progress, links, buttons, pause", async () => {
  const { manifest, source } = load("discord-presence");
  const config = {
    "status-line": "Title", "show-cover": false, "show-album": false, "show-progress": false,
    "clickable-links": false, "show-paused": true, "button-1": "None", "button-2": "song.link",
  };
  const fake = serviceAmpify(manifest, { config });
  fake.world.getAnswer = () => itunes();
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  await settle();
  const shown = fake.world.activities.at(-1);
  assert.equal(shown.statusDisplay, "details");
  assert.equal(shown.largeImage, "ampify");
  assert.equal(shown.largeText, undefined);  // Discord writes it as a third line
  assert.equal(shown.startMs, undefined);
  assert.equal(shown.detailsUrl, undefined);
  assert.deepEqual(shown.buttons, [{ label: "Other platforms", url: "https://song.link/i/42" }]);

  fake.emit("statechange", { ...fake.world.state, playing: false });
  assert.equal(fake.world.cleared, 1);  // only the one at start
  assert.equal(fake.world.activities.at(-1).smallText, "Paused");
  assert.equal(fake.world.activities.at(-1).smallImage, "paused");
});

test("discord-presence puts a small logo on the cover when asked, not on the logo itself nor over the pause badge", async () => {
  const { manifest, source } = load("discord-presence");
  const shownWith = async (config) => {
    const fake = serviceAmpify(manifest, { config: { "show-paused": true, ...config } });
    fake.world.getAnswer = () => itunes();
    runIn(source, fake.context);
    fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
    await settle();
    const small = [fake.world.activities.at(-1).smallImage];
    fake.emit("statechange", { ...fake.world.state, playing: false });
    return [...small, fake.world.activities.at(-1).smallImage];
  };
  assert.deepEqual(await shownWith({}), [undefined, "paused"]);
  const [logo, badge] = await shownWith({ "show-logo": true });
  assert.match(logo, /^https:\/\/is1-ssl\.mzstatic\.com\/.{1,220}\.jpg$/);  // Discord takes 256 characters
  assert.equal(badge, "paused");
  assert.deepEqual(await shownWith({ "show-logo": true, "show-cover": false }), [undefined, "paused"]);
});

test("discord-presence shows your own button, and leaves it out without a label or a plain https link", async () => {
  const { manifest, source } = load("discord-presence");
  const buttons = (label, url) => {
    const config = { "button-1": "Custom button", "button-2": "None", "custom-label": label, "custom-url": url };
    const fake = serviceAmpify(manifest, { config });
    runIn(source, fake.context);
    fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
    fake.runTimeouts();
    return fake.world.activities.at(-1).buttons;
  };
  const url = "https://example.com/me";
  assert.deepEqual(buttons(" My page ", url), [{ label: "My page", url }]);
  assert.equal(buttons("🎵".repeat(40), url)[0].label, "🎵".repeat(32));
  assert.deepEqual(buttons("", url), []);
  assert.deepEqual(buttons("My page", "http://example.com/me"), []);
  assert.deepEqual(buttons("My page", "https://example.com/é"), []);
});

test("discord-presence needs nothing set: it goes through Ampify's Discord application", () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { language: "en" });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 200_000));
  fake.runTimeouts();
  assert.equal(fake.world.activities.at(-1).clientId, "1566762712413904957");
});

test("discord-presence speaks French on a French Windows", () => {
  const { manifest, source } = load("discord-presence");
  const fake = serviceAmpify(manifest, { language: "fr" });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "", "Artiste"), 200_000));
  fake.runTimeouts();
  assert.equal(fake.world.activities.at(-1).details, "Titre inconnu");
  assert.equal(fake.world.activities.at(-1).buttons[0].label, "Écouter sur Apple Music");
});

test("scrobbler signs its Last.fm calls and scrobbles after half the track", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "cle", apiSecret: "secret", sessionKey: "session" } });
  runIn(source, fake.context);
  assert.equal(fake.world.posts.length, 0);

  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 180_000));
  await settle();
  assert.equal(fake.world.posts.length, 1);
  const nowPlaying = new URLSearchParams(fake.world.posts[0].body);
  assert.equal(nowPlaying.get("method"), "track.updateNowPlaying");
  // api_sig: the sorted parameters as "namevalue", then the secret, in MD5; "format" is left out.
  const names = [...nowPlaying.keys()].filter((name) => name !== "api_sig" && name !== "format").sort();
  const expected = createHash("md5").update(names.map((n) => n + nowPlaying.get(n)).join("") + "secret").digest("hex");
  assert.equal(nowPlaying.get("api_sig"), expected);
  assert.equal(nowPlaying.get("format"), "json");

  fake.tick(60_000);
  assert.equal(fake.storage.get("pending"), undefined);  // a third of the track: not yet
  fake.tick(30_000);
  await settle();
  const scrobble = new URLSearchParams(fake.world.posts.at(-1).body);
  assert.equal(scrobble.get("method"), "track.scrobble");
  assert.equal(scrobble.get("track"), "Title");
  assert.equal(scrobble.get("timestamp"), String(Math.floor(1_700_000_000_000 / 1000)));
  assert.deepEqual(fake.storage.get("pending"), []);
  assert.equal(fake.storage.get("total"), 1);

  // A track of 30 seconds or less never counts.
  fake.emit("trackchange", playing(song("2", "Jingle", "Radio"), 20_000));
  fake.tick(20_000);
  fake.emit("trackchange", playing(song("3", "Sequel", "Artist"), 300_000));
  assert.equal(fake.storage.get("total"), 1);
});

// Apple's search finds a song with `credit`, whose artist is 7; `names` are the credits of that artist and of its songs.
const appleArtist = (credit, ...names) => (url) => ({
  status: 200,
  text: JSON.stringify({ results: url.includes("/search?")
    ? [{ artistId: 9, artistName: "Someone Else" }, { artistId: 7, artistName: credit }]
    : names.map((artistName, index) => ({ wrapperType: index ? "track" : "artist", artistId: 7, artistName })) }),
});

// As in Apple Music's audio process, where a track has no catalog id.
async function scrobbledArtists(credit, getAnswer) {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { sessionKey: "session" } });
  fake.world.getAnswer = getAnswer;
  runIn(source, fake.context);
  fake.emit("trackchange", playing({ ...song("1", "Title", credit), catalogId: "" }, 180_000));
  await settle();
  fake.tick(90_000);
  await settle();
  const sent = fake.world.posts.map((post) => new URLSearchParams(post.body));
  assert.deepEqual(sent.map((post) => post.get("method")), ["track.updateNowPlaying", "track.scrobble"]);
  return { artists: sent.map((post) => post.get("artist")), gets: fake.world.gets };
}

test("scrobbler leaves Apple's Single and EP out of the album's name", async () => {
  const { manifest, source } = load("scrobbler");
  for (const [album, sent] of [
    ["Legends Never Die - Single", "Legends Never Die"], ["Hey Mama [Remixes] - EP", "Hey Mama [Remixes]"],
    ["Single", "Single"], ["Songs - EPilogue", "Songs - EPilogue"], ["", ""],
  ]) {
    const fake = serviceAmpify(manifest, { config: { sessionKey: "session" } });
    runIn(source, fake.context);
    fake.emit("trackchange", playing(song("1", "Title", "Artist", album), 180_000));
    await settle();
    fake.tick(90_000);
    await settle();
    const albums = fake.world.posts.map((post) => new URLSearchParams(post.body).get("album"));
    assert.deepEqual(albums.map((name) => name ?? ""), [sent, sent]);
  }
});

test("scrobbler sends the first artist of a song by several", async () => {
  const duo = "Ellie Goulding & Juice WRLD";
  const several = await scrobbledArtists(duo, appleArtist(duo, "Ellie Goulding", duo));
  assert.deepEqual(several.artists, ["Ellie Goulding", "Ellie Goulding"]);
  assert.equal(several.gets.length, 2, "asked once per credit");
  const band = await scrobbledArtists("Earth, Wind & Fire", appleArtist("Earth, Wind & Fire", "Earth, Wind & Fire"));
  assert.deepEqual(band.artists, ["Earth, Wind & Fire", "Earth, Wind & Fire"]);
});

test("scrobbler finds the first artist whatever joins the names, and asks nothing for a name of one word", async () => {
  for (const credit of ["Coldplay X BTS", "Coldplay x We Are KING x Jacob Collier", "Coldplay × BTS", "Coldplay/BTS"]) {
    const { artists } = await scrobbledArtists(credit, appleArtist(credit, "Coldplay", credit));
    assert.deepEqual(artists, ["Coldplay", "Coldplay"], credit);
  }
  const band = "Nick Cave & The Bad Seeds";  // a song of the band is credited to its singer alone
  assert.deepEqual((await scrobbledArtists(band, appleArtist(band, band, "Nick Cave"))).artists, [band, band]);
  const alone = await scrobbledArtists("Tyler Childers", appleArtist("Tyler Childers", "Tyler Childers"));
  assert.deepEqual(alone.artists, ["Tyler Childers", "Tyler Childers"]);
  assert.deepEqual((await scrobbledArtists("Beyoncé", appleArtist("Beyoncé", "Beyoncé"))).gets, []);
});

test("scrobbler finds the first artist by its songs when Apple writes its name in another alphabet", async () => {
  const credit = "超特急 & DISH//";
  const { artists } = await scrobbledArtists(credit, appleArtist(credit, "chotokkyu", credit, "超特急"));
  assert.deepEqual(artists, ["超特急", "超特急"]);
});

test("scrobbler keeps the whole credit when Apple cannot tell the first artist", async () => {
  const credit = "One & Two";
  const answers = [() => ({ status: 0, text: "" }), () => ({ status: 200, text: "{}" }), appleArtist(credit, "Other"),
    appleArtist("One & Three", "One")];
  for (const answer of answers) {
    assert.deepEqual((await scrobbledArtists(credit, answer)).artists, [credit, credit]);
  }
});

test("scrobbler keeps a refused listen for later", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" } });
  fake.world.postStatus = 503;
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 600_000));
  fake.tick(240_000);  // four minutes are enough for a long track
  await settle();
  assert.equal(fake.storage.get("pending").length, 1);
  assert.match(fake.world.logs.at(-1), /trying again/);
});

test("scrobbler sends again after Ampify refused a request", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" } });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 600_000));
  await settle();
  fake.world.postRejects = 1;
  fake.tick(240_000);
  await settle();
  assert.equal(fake.storage.get("pending").length, 1);
  fake.emit("trackchange", playing(song("2", "Next", "Artist"), 600_000));
  fake.tick(240_000);
  await settle();
  assert.deepEqual(fake.storage.get("pending"), []);
});

test("scrobbler does not queue a play Last.fm would refuse for good", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" } });
  fake.world.postStatus = 400;
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Untagged", ""), 600_000));
  fake.tick(240_000);
  await settle();
  assert.equal(fake.storage.get("pending"), undefined);
});

test("scrobbler leaves out a waiting play that Last.fm refuses for good, and sends the next one", async () => {
  const { manifest, source } = load("scrobbler");
  const play = (track) => ({ artist: "Artist", track, album: "Album", timestamp: 1_699_999_000, duration: 180 });
  const storage = new Map([["pending", [play("Refused"), play("Good")]]]);
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" }, storage });
  fake.world.answers = { "track.scrobble": [{ status: 400, text: JSON.stringify({ error: 6, message: "Invalid parameters" }) }, lastfm({})] };
  runIn(source, fake.context);
  await settle();
  await settle();
  assert.deepEqual(fake.world.posts.map((post) => new URLSearchParams(post.body).get("track")), ["Refused", "Good"]);
  assert.deepEqual(storage.get("pending"), []);
});

test("scrobbler loses no play counted while another is sent and the list is full", async () => {
  const { manifest, source } = load("scrobbler");
  const play = (index) => ({ artist: "Artist", track: "Old " + index, album: "Album", timestamp: 1_699_000_000 + index, duration: 180 });
  const storage = new Map([["pending", Array.from({ length: 200 }, (_, index) => play(index))]]);
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" }, storage });
  runIn(source, fake.context);  // the first one leaves
  fake.emit("trackchange", playing(song("1", "New", "Artist"), 600_000));
  fake.tick(240_000);
  for (let i = 0; i < 1200 && storage.get("pending").length > 0; i++) await settle();
  const sent = fake.world.posts.map((post) => new URLSearchParams(post.body)).filter((body) => body.get("method") === "track.scrobble");
  assert.deepEqual(sent.map((body) => body.get("track")), [...Array.from({ length: 200 }, (_, index) => "Old " + index), "New"]);
});

test("scrobbler does not count the hours the PC slept, nor lose a play when its clock is set back", async () => {
  const { manifest, source } = load("scrobbler");
  const start = () => {
    const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" } });
    runIn(source, fake.context);
    fake.emit("trackchange", playing(song("1", "Title", "Artist"), 600_000));
    fake.tick(15_000);
    return fake;
  };
  const slept = start();
  slept.tick(8 * 3600_000);  // the lid closed on a song 15 s in, opened in the morning
  slept.tick(15_000);
  assert.equal(slept.storage.get("total"), undefined);

  const setBack = start();
  setBack.tick(-3600_000);
  for (let i = 0; i < 16; i++) setBack.tick(15_000);
  assert.equal(setBack.storage.get("total"), 1);
});

test("scrobbler counts a play whose length comes after the change of song", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" } });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 0));
  fake.emit("statechange", playing(song("1", "Title", "Artist"), 180_000));
  fake.tick(105_000);
  await settle();
  assert.equal(fake.storage.get("total"), 1);
});

test("scrobbler counts each turn of a repeated song", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" } });
  runIn(source, fake.context);
  const at = (positionMs) => ({ ...playing(song("1", "Title", "Artist"), 180_000), positionMs });
  fake.emit("trackchange", at(0));
  fake.tick(105_000);
  fake.emit("statechange", at(175_000));
  assert.equal(fake.storage.get("total"), 1);
  fake.emit("statechange", at(2_000));  // no change of song: Apple starts it again
  fake.tick(105_000);
  await settle();
  assert.equal(fake.storage.get("total"), 2);
});

test("scrobbler says when Last.fm no longer allows it, and keeps the play", async () => {
  const { manifest, source } = load("scrobbler");
  const storage = new Map([["session", { name: "lea", key: "sk1" }]]);
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s" }, storage });
  fake.world.answers = { "track.scrobble": [{ status: 403, text: JSON.stringify({ error: 9 }) }] };
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 180_000));
  fake.tick(105_000);
  await settle();
  assert.equal(storage.has("session"), false);
  assert.equal(storage.get("pending").length, 1);
  assert.match(fake.world.notes.at(-1).text, /not connected/);
});

const lastfm = (value) => ({ status: 200, text: JSON.stringify(value) });

test("scrobbler connects a Last.fm account from the page it opens", async () => {
  const { manifest, source } = load("scrobbler");
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s" } });
  fake.world.answers = {
    "auth.getToken": [lastfm({ token: "tok" })],
    "auth.getSession": [{ status: 403, text: JSON.stringify({ error: 14 }) }, lastfm({ session: { name: "lea", key: "sk1" } })],
  };
  runIn(source, fake.context);
  await settle();
  assert.deepEqual(fake.world.opened, ["https://www.last.fm/api/auth/?api_key=k&token=tok"]);
  assert.match(fake.world.notes[0].text, /Allow Ampify/);

  fake.tick(5_000);  // not allowed yet
  await settle();
  assert.equal(fake.storage.get("session"), undefined);
  fake.tick(5_000);
  await settle();
  assert.deepEqual(fake.storage.get("session"), { name: "lea", key: "sk1" });
  assert.equal(fake.world.notes.at(-1).text, "Connected to Last.fm as lea.");
  const asked = fake.world.posts.length;
  fake.tick(5_000);
  assert.equal(fake.world.posts.length, asked, "it stops asking once connected");

  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 180_000));
  await settle();
  assert.equal(new URLSearchParams(fake.world.posts.at(-1).body).get("sk"), "sk1");
});

test("scrobbler opens Last.fm's page once a day at most", async () => {
  const { manifest, source } = load("scrobbler");
  const storage = new Map([["askedAt", 1_700_000_000_000 - 3_600_000]]);
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s" }, storage, language: "fr" });
  runIn(source, fake.context);
  await settle();
  assert.deepEqual(fake.world.opened, []);
  assert.match(fake.world.logs.at(-1), /pas encore connecté/);
});

test("scrobbler signs out when its setting is turned off", async () => {
  const { manifest, source } = load("scrobbler");
  const storage = new Map([["session", { name: "lea", key: "sk1" }], ["askedAt", 1]]);
  const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", connect: false }, storage });
  runIn(source, fake.context);
  fake.emit("trackchange", playing(song("1", "Title", "Artist"), 180_000));
  await settle();
  assert.equal(storage.has("session"), false);
  assert.equal(storage.has("askedAt"), false, "turning it on again asks at once");
  assert.deepEqual(fake.world.posts, []);
});

test("the simplest and the service examples declare exactly the permissions they use", () => {
  const permissionsOf = {
    audio: ["audio.analyze"],
    storage: ["storage"],
    player: ["player.read"],
    discord: ["ipc.discord"],
    fs: ["fs.output"],
    ui: ["ui.panel"],
    notify: ["notifications"],
  };
  // The hosts each example reaches with Ampify.http (the other addresses it holds are links shown to people).
  const hostsOf = {
    "discord-presence": ["network:music.apple.com", "network:amp-api.music.apple.com", "network:mvod.itunes.apple.com",
      "network:itunes.apple.com",
      "network:api.deezer.com", "network:envs.sh", "network:pomf.lain.la", "network:pomf2.lain.la", "network:x0.at", "network:litterbox.catbox.moe"],
    scrobbler: ["network:ws.audioscrobbler.com", "network:www.last.fm", "network:itunes.apple.com"],
  };
  for (const name of ["hello-extension", "audio-meter", "discord-presence", "scrobbler"]) {
    const { manifest, source } = load(name);
    const needed = new Set([...source.matchAll(/Ampify\.(\w+)/g)].flatMap((match) =>
      match[1] === "http" ? hostsOf[name] : permissionsOf[match[1]] ?? []));
    assert.deepEqual([...(manifest.permissions ?? [])].sort(), [...needed].sort(), name);
  }
});

// Ampify.i18n as the kernel gives it: the texts of `language`, then English, then the key itself.
function fakeI18n(language) {
  const tables = {};
  return {
    language,
    tables,
    define(messages) {
      for (const [code, table] of Object.entries(messages)) tables[code] = { ...tables[code], ...table };
    },
    t(key, values = {}) {
      const text = tables[language]?.[key] ?? tables.en?.[key] ?? key;
      return String(text).replace(/\{(\w+)\}/g, (all, name) => (name in values ? String(values[name]) : all));
    },
    number: (value) => new Intl.NumberFormat(language).format(value),
    date: (time) => new Intl.DateTimeFormat(language, { dateStyle: "medium" }).format(new Date(time)),
    time: (time) => new Intl.DateTimeFormat(language, { timeStyle: "short" }).format(new Date(time)),
  };
}

test("now-playing opens Apple's full-screen player from the playback bar", () => {
  const dir = join(examples, "..", "extensions", "now-playing");  // ships with Ampify, in extensions/
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const buttons = [];
  let opened = 0;
  const ui = {
    playbar: { addButton: (button) => (need("ui.playbar"), buttons.push(button)) },
    applePlayer: { open: () => (need("ui.fullscreen"), opened++) },
  };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: { ui, i18n: fakeI18n("en") } });
  assert.equal(buttons.length, 1);
  assert.equal(buttons[0].label, "Now Playing");
  assert.equal(buttons[0].icon, "");
  assert.equal(opened, 0, "nothing opens before the button is clicked");
  buttons[0].onClick();
  assert.equal(opened, 1);
});

test("now-playing speaks French on a French Windows", () => {
  const dir = join(examples, "..", "extensions", "now-playing");
  const buttons = [];
  const ui = { playbar: { addButton: (button) => buttons.push(button) }, applePlayer: { open: () => {} } };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: { ui, i18n: fakeI18n("fr") } });
  assert.equal(buttons[0].label, "À l'écoute");
});

test("volume-percentage shows the slider's volume in the playback bar and follows it", () => {
  const { manifest, source } = load("volume-percentage");
  const granted = new Set(manifest.permissions ?? []);
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  let volume = null;
  const buttons = [];
  const labels = [];
  const intervals = [];
  const stops = [];
  const Ampify = {
    audio: { volume: () => (need("player.read"), volume) },
    ui: {
      playbar: { addButton: (button) => (need("ui.playbar"), buttons.push(button), 7) },
      setLabel: (id, text) => labels.push([id, text]),
    },
    onStop: (fn) => stops.push(fn),
  };
  let cleared = null;
  runIn(source, { Ampify, setInterval: (fn, ms) => intervals.push({ fn, ms }) - 1, clearInterval: (id) => (cleared = id) });
  assert.equal(buttons[0].label, "– %", "unknown until Apple Music sets it");
  volume = 0.1778;  // -15 dB: Apple Music's slider is half way
  intervals[0].fn();
  assert.deepEqual(labels, [[7, "50 %"]]);
  intervals[0].fn();
  assert.equal(labels.length, 1, "the same volume is not written again");
  assert.equal(buttons[0].onClick, undefined, "a text of the bar, not a button");
  volume = 1;
  intervals[0].fn();
  assert.deepEqual(labels.at(-1), [7, "100 %"]);
  volume = 0;
  intervals[0].fn();
  assert.deepEqual(labels.at(-1), [7, "0 %"], "muted");
  stops[0]();
  assert.equal(cleared, 0);
});

test("volume-percentage still loads on an Ampify that wants an onClick", () => {
  const { source } = load("volume-percentage");
  const buttons = [];
  const Ampify = {
    audio: { volume: () => 1 },
    ui: {
      playbar: {
        addButton: (button) => {
          if (typeof button.onClick !== "function") throw new TypeError("ui: onClick expects a function");
          return buttons.push(button);
        },
      },
      setLabel: () => {},
    },
    onStop: () => {},
  };
  runIn(source, { Ampify, setInterval: () => 0, clearInterval: () => {} });
  assert.equal(buttons.length, 1);
  assert.equal(buttons[0].label, "100 %");
});

// Runs listening-stats with its storage, a library, Apple's catalog and a page on the period of the world; every call
// that needs a permission checks it against the manifest.
function statsAmpify({ stored = new Map(), period = "all", tracks = [], find = () => null, language = "en", clock = Date, effects = false, quota = Infinity } = {}) {
  const { manifest, source } = load("listening-stats");
  const granted = new Set(manifest.permissions ?? []);
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const world = { period, state: null, tracks, find, reads: 0, listeners: {}, entries: [], intervals: [], opened: [], gets: [], logs: [],
                  found: [], drawn: [], copies: 0, saves: [], surfaces: {}, cached: new Map() };
  const Ampify = {
    React: {
      h: (type, props, ...children) => ({ type, props: props ?? {}, children }),
      Fragment: "fragment",
      // The page opens on "all"; the tests choose its period, and the shape of the picture to share.
      useState: (v) => [v === "all" ? world.period : v === "story" ? world.shape ?? v : v === "" ? world.color ?? v : typeof v === "function" ? v() : v, () => {}],
      useMemo: (make) => make(),
      useEffect: (run) => void (effects && run()),
    },
    ReactDOM: {
      render: (element, surface) => (need("ui.page"), typeof surface === "string" && need("ui.popup"), world.surfaces[surface.page ?? surface] = element),
      unmountComponentAtNode: () => {},
    },
    components: { Button: "Button", Card: "Card", Tabs: "Tabs", Text: "Text" },
    i18n: fakeI18n(language),
    storage: {
      get: (key, fallback) => (need("storage"), stored.has(key) ? structuredClone(stored.get(key)) : fallback),
      set: (key, value) => {
        need("storage");
        const others = [...stored].filter(([name]) => name !== key).map(([, kept]) => JSON.stringify(kept).length);
        if (others.reduce((sum, size) => sum + size, JSON.stringify(value).length) > quota) {
          throw Object.assign(new Error("storage full"), { name: "QuotaExceeded" });
        }
        stored.set(key, structuredClone(value));
      },
    },
    cache: { get: (key, fallback) => world.cached.get(key) ?? fallback, set: (key, value) => world.cached.set(key, structuredClone(value)) },
    library: {
      tracks: () => (need("library.read"), world.reads++, Promise.resolve(world.tracks)),
      artwork: async (id) => (need("library.read"), id === "2A" ? "C:\\Music\\artwork\\A1_sk1.png" : ""),
    },
    music: { find: async (what) => (world.found.push(what), world.find(what)) },
    color: { fromArtwork: async () => ({ DARK_VIBRANT: "#C83020" }) },
    picture: {
      draw: async (picture) => {
        world.drawn.push(structuredClone(picture));
        return { src: "ampify-picture://1", copy: () => (need("clipboard.write"), world.copies++, true), save: (name) => (need("fs.output"), world.saves.push(name), true) };
      },
    },
    http: {
      open: (url) => world.opened.push(url),
      get: async (url) => {
        need("network:" + new URL(url).host);
        world.gets.push(url);
        return world.reply(url);
      },
    },
    log: (line) => world.logs.push(line),
    player: { state: () => (need("player.read"), world.state), on: (name, run) => (world.listeners[name] = run) },
    ui: { sidebar: { addItem: (item) => (need("ui.sidebar"), world.entries.push(item)) }, navigate: (page) => world.opened.push(page) },
    onStop: (run) => (world.stop = run),
  };
  const context = { Ampify, Date: clock, setInterval: (run, ms) => world.intervals.push({ run, ms }), clearInterval: () => {} };
  runIn(source, context);
  const expand = (node) => {
    if (Array.isArray(node)) return node.map(expand);
    if (!node || typeof node !== "object") return node;
    if (typeof node.type === "function") return expand(node.type({ ...node.props, children: node.children.length === 1 ? node.children[0] : node.children }));
    return { ...node, children: node.children.flat().map(expand) };
  };
  return {
    world, stored, context, Ampify,
    tick: (times = 1) => {
      for (let i = 0; i < times; i++) world.intervals.find((interval) => interval.ms === 5000).run();
    },
    draw: () => expand(context.render()),
    drawn: (surface) => expand(world.surfaces[surface]),
  };
}

const statsNodes = (node) => (!node || typeof node !== "object" ? [] : [node, ...node.children.flatMap(statsNodes)]);
const statsClick = (page, text) => statsNodes(page).find((node) => node.props.onClick && (historyTexts(node).includes(text) || node.props.label === text)).props.onClick();

test("listening-stats counts a play after 30 seconds of listening, once, and the time listened", () => {
  const { world, stored, tick, draw, context } = statsAmpify();
  world.state = { playing: true, track: { id: "t-1", title: "Lucid Dreams", artist: "Juice WRLD", album: "Goodbye" } };
  assert.equal(world.entries[0].label, "Listening stats");
  assert.equal(typeof context.render, "function", "the page renders through render()");
  const counted = () => (world.stop(), stored.get("all").songs["t-1"]);  // written once a minute, and when it stops
  tick(5);
  assert.equal(counted().plays, 0, "25 seconds are not a play yet");
  tick(5);
  assert.equal(counted().plays, 1);
  assert.equal(counted().ms, 50000);
  assert.equal(counted().album, "Goodbye");
  world.state = { ...world.state, playing: false };
  tick();
  assert.equal(counted().ms, 50000, "a pause adds nothing");
  world.listeners.trackchange();
  world.state = { ...world.state, playing: true };
  tick(6);
  assert.equal(counted().plays, 2, "played again, counted again");
  // Repeat one: Apple starts the song again without a track change; its position falls back to the start.
  world.state = { ...world.state, positionMs: 150000 };
  tick();
  world.state = { ...world.state, positionMs: 2000 };
  tick(6);
  assert.equal(counted().plays, 3, "repeated from its start, counted again");

  const year = String(new Date().getFullYear());
  const sum = (values) => values.reduce((all, ms) => all + ms, 0);
  assert.deepEqual(counted().years, { [year]: [3, counted().ms] }, "the year keeps its own counts");
  assert.equal(sum(stored.get("all").hours), counted().ms, "each 5 s goes to its hour");
  assert.equal(sum(stored.get("years")[year]), counted().ms);
  assert.equal(sum(Object.values(stored.get("totals"))), counted().ms, "and to its day");

  // The interface's boolean props are given booleans.
  for (const period of ["week", "month", year]) {
    world.period = period;
    const page = draw();
    assert.ok(historyTexts(page).includes("Lucid Dreams") && historyTexts(page).includes("Juice WRLD"), period);
    for (const node of statsNodes(page)) if ("grow" in node.props) assert.equal(typeof node.props.grow, "boolean", "grow takes true or false");
  }
});

test("listening-stats takes the counts kept before the years, once", () => {
  const at = (year) => new Date(year, 5, 1).getTime();
  const songs = { a: { title: "Old", artist: "A", album: "One", plays: 4, ms: 240000, first: at(2025), last: at(2026) },
                  b: { title: "New", artist: "B", album: "Two", plays: 2, ms: 120000, first: at(2026), last: at(2026) } };
  const hours = Array.from({ length: 24 }, (_, hour) => hour);
  const stored = new Map([["all", { songs, hours }], ["days", { "2026-06-01": { songs: { b: songs.b }, hours } }]]);
  statsAmpify({ stored });
  assert.deepEqual(stored.get("all").songs.a.years, { 2025: [4, 240000] }, "the year it was first heard in");
  assert.deepEqual(stored.get("all").songs.b.years, { 2026: [2, 120000] });
  assert.deepEqual(stored.get("all").hours, hours, "what was counted stays");
  assert.deepEqual(stored.get("years"), { 2025: hours });
  assert.deepEqual(stored.get("totals"), { "2026-06-01": 120000 });
  const before = JSON.stringify([...stored]);
  statsAmpify({ stored });
  assert.equal(JSON.stringify([...stored]), before, "the next start changes nothing");
});

test("playback-speed puts the last speed back without opening its popup", () => {
  const source = readFileSync(join(examples, "..", "extensions", "playback-speed", "main.js"), "utf-8");
  const rates = [];
  let drawn = 0;
  let open = null;
  const Ampify = {
    React: { h: () => null },
    ReactDOM: { createRoot: () => ({ render: () => drawn++, unmount: () => {} }) },
    components: {},
    i18n: fakeI18n("en"),
    storage: { get: (key) => (key === "rate" ? 1.25 : undefined), set: () => {} },
    player: { setRate: (rate) => rates.push(rate), preservesPitch: () => true },
    ui: { setActive: () => {}, setLabel: () => {}, playbar: { addButton: (button) => (open = button.onClick) } },
    onStop: () => {},
  };
  runIn(source, { Ampify });
  assert.deepEqual(rates, [1.25]);
  assert.equal(drawn, 0);
  open();
  assert.equal(drawn, 1);
});

test("listening-stats makes room when its storage is full, keeping the song playing", () => {
  const songs = Object.fromEntries(Array.from({ length: 3000 }, (_, i) => ["old-" + i,
    { title: "Song " + i, artist: "Artist", album: "Album", plays: 1 + (i % 7), ms: 1000, first: 1, last: 1 + i, years: { 1970: [1, 1000] } }]));
  const stored = new Map([["all", { songs }], ["totals", {}]]);
  const { world, tick } = statsAmpify({ stored, quota: JSON.stringify({ songs }).length });
  world.state = { playing: true, track: { id: "now", title: "Now", artist: "Artist" } };
  tick(6);
  assert.equal(stored.get("all").songs.now.plays, 1);
  assert.ok(Object.keys(stored.get("all").songs).length > 2000, "only what it takes goes");
  assert.equal(stored.get("all").songs["old-0"], undefined, "the least played and oldest first");
});

// Four weeks and a year of listening: 40 songs of 40 albums by 12 artists.
function fullStats() {
  const now = new Date();
  const day = (offset) => {
    const date = new Date(now.getFullYear(), now.getMonth(), now.getDate() - offset);
    const two = (n) => String(n).padStart(2, "0");
    return `${date.getFullYear()}-${two(date.getMonth() + 1)}-${two(date.getDate())}`;
  };
  const year = String(now.getFullYear());
  const hours = Array.from({ length: 24 }, (_, hour) => 60000 * (1 + hour));
  const songs = Object.fromEntries(Array.from({ length: 40 }, (_, i) => ["t-" + i, {
    title: "Song " + i, artist: "Artist " + (i % 12), album: "Album " + i, plays: i + 1, ms: 60000 * (i + 1), first: 1, last: 2, years: { [year]: [i + 1, 60000 * (i + 1)] } }]));
  return { year, stored: new Map([
    ["days", Object.fromEntries(Array.from({ length: 28 }, (_, offset) => [day(offset), { songs, hours }]))],
    ["all", { songs, hours }], ["years", { [year]: hours, [year - 1]: hours }],
    ["totals", Object.fromEntries(Array.from({ length: 380 }, (_, offset) => [day(offset), 60000 * (1 + (offset * 7) % 60)]))]]) };
}

test("listening-stats stays under 300 nodes and 8 levels, whatever the period", async () => {
  const { stored, year } = fullStats();
  const fake = statsAmpify({ stored, find: ({ name }) => ({ id: name, name, artwork: "https://is1-ssl.mzstatic.com/a/600x600bb.jpg", url: "", color: "#C8A060" }), effects: true });
  const depth = (node) => (!node || typeof node !== "object" ? 0 : (node.type === "fragment" ? 0 : 1) + Math.max(0, ...node.children.map(depth)));
  fake.draw();
  await settle();  // the library is read
  fake.draw();
  for (let i = 0; i < 80; i++) await settle();
  assert.equal(fake.world.cached.size, 1, "the artworks are kept for the next time");
  const asked = fake.world.found.length;
  for (const period of ["week", "month", year, String(year - 1), "all"]) {
    fake.world.period = period;
    const page = fake.draw();
    const nodes = statsNodes(page);
    assert.ok(nodes.length < 300, `${period}: ${nodes.length} nodes, 300 at most`);
    assert.ok(depth(page) <= 8, `${period}: ${depth(page)} levels, 8 at most`);
    for (const icon of nodes.filter((node) => node.type === "icon")) {
      assert.ok(icon.props.icon.length <= 8000, "an icon holds 8,000 characters: " + icon.props.icon.length);
      for (const [, path] of icon.props.icon.matchAll(/ d="([^"]*)"/g)) assert.ok(path.length <= 4000, "a path of " + path.length);
    }
    if (period !== String(year - 1)) assert.ok(nodes.filter((node) => node.type === "image").length > 20, period + ": the covers show");
  }
  await settle();
  assert.equal(fake.world.found.length, asked, "an artwork found is not asked again");
});

test("listening-stats puts an album with guests together, under its own cover", async () => {
  const track = (title, artist, playCount) => ({ title, artist, album: "Utopia", albumArtist: "Travis Scott", playCount, durationMs: 60000 });
  const fake = statsAmpify({ tracks: [track("Hyaena", "Travis Scott", 3), track("K-Pop", "Travis Scott, Bad Bunny & The Weeknd", 2)], effects: true });
  fake.draw();
  for (let i = 0; i < 6; i++) await settle();
  const page = fake.draw();
  assert.equal(statsNodes(page).filter((node) => node.props.ratio === 1).length, 1, "one album");
  assert.deepEqual(fake.world.found.filter(({ kind }) => kind === "album").map(({ name, artist }) => [name, artist]).slice(0, 1), [["Utopia", "Travis Scott"]]);
});

test("listening-stats shows the cover of one's own files, which Apple's catalog does not have", async () => {
  const track = (title, album, id) => ({ persistentId: id, title, artist: "X", album, albumArtist: "", playCount: 3, durationMs: 60000 });
  const fake = statsAmpify({ effects: true, tracks: [track("One", "Mine", "2A"), track("Two", "Bare", "2B")] });
  for (let drawn = 0; drawn < 2; drawn++) {  // the library read, then the covers of what it shows
    fake.draw();
    for (let i = 0; i < 20; i++) await settle();
  }
  const shown = statsNodes(fake.draw()).filter((node) => node.type === "image").map((node) => node.props.src);
  assert.ok(shown.length > 0 && shown.every((src) => src === "C:\\Music\\artwork\\A1_sk1.png"), shown.join(" "));
  assert.equal(await fake.context.coverColor([{ kind: "album", name: "Mine", artist: "X" }]), null, "its colour is not read");
});

test("listening-stats adds up the library once for each reading of it", async () => {
  const track = (title, artist, album, playCount, durationMs = 60000) => ({ title, artist, album, albumArtist: "", playCount, durationMs });
  const fake = statsAmpify({ effects: true, tracks: [track("Two", "A", "X", 2), track("Never", "A", "X", 0), track("Three", "B", "Y", 3),
    track("Longer two", "A feat. C", "X", 2, 90000), ...Array.from({ length: 6 }, (_, i) => track("One " + i, "B", "Z", 1))] });
  fake.draw();
  await settle();
  const view = fake.context.viewOf("all");
  assert.deepEqual([...view.songs.map((song) => song.title)], ["Three", "Longer two", "Two", "One 0", "One 1"], "the most played, then the longest heard");
  assert.deepEqual(Object.fromEntries(view.albums.map(({ name, plays }) => [name, plays])), { X: 4, Y: 3, Z: 6 });
  assert.deepEqual([view.plays, view.songCount], [13, 9]);
  assert.equal(fake.context.viewOf("all").songs, view.songs, "drawn again, not added up again");
});

test("listening-stats keeps in the old year the counts without a date when it updates in January", () => {
  inParisAt("2027-01-02T12:00:00Z", (clock) => {
    const song = (more) => ({ title: "Old", artist: "A", album: "One", plays: 4, ms: 240000, ...more });
    const years = (stored) => {
      statsAmpify({ stored, clock });
      return Object.keys(stored.get("all").songs.a.years);
    };
    const dated = song({ first: Date.parse("2026-11-20T12:00:00Z"), last: Date.parse("2027-01-01T12:00:00Z") });
    assert.deepEqual(years(new Map([["all", { songs: { a: song(), b: dated } }]])), ["2026"], "as the oldest listen known");
    assert.deepEqual(years(new Map([["all", { songs: { a: song() } }], ["days", { "2026-12-20": { songs: { a: song() } } }]])), ["2026"], "or as the oldest day kept");
    assert.deepEqual(years(new Map([["all", { songs: { a: song() } }]])), ["2027"], "nothing tells: now");
  });
});

test("listening-stats comes back from a song to the artist it was opened from", () => {
  const year = String(new Date().getFullYear());
  const song = { title: "Halo", artist: "Beyoncé", album: "I Am", plays: 2, ms: 120_000, years: { [year]: [2, 120_000] } };
  const fake = statsAmpify({ stored: new Map([["all", { songs: { "t-1": song } }], ["totals", {}]]), period: year });
  fake.draw();
  fake.context.openDetail({ kind: "artist", name: "Beyoncé" });
  const artistPage = fake.world.opened.at(-1);
  fake.context.openDetail({ kind: "song", name: "Halo", artist: "Beyoncé" });
  assert.notEqual(fake.world.opened.at(-1), artistPage, "the arrow goes back one path at a time");
  assert.ok(historyTexts(fake.drawn(artistPage)).includes("Artist"));
  assert.ok(historyTexts(fake.drawn(fake.world.opened.at(-1))).includes("Song"));
});

test("listening-stats draws the picture to share with its covers, its total and its artists", async () => {
  const { stored, year } = fullStats();
  const fake = statsAmpify({ stored, period: year, effects: true,
                             find: ({ name }) => ({ id: name, name, artwork: "https://is1-ssl.mzstatic.com/" + encodeURIComponent(name) + "/600x600bb.jpg", url: "", color: "#C8A060" }) });
  fake.draw();
  for (let i = 0; i < 80; i++) await settle();
  assert.equal(await fake.context.coverColor([{ kind: "album", name: "Album 39", artist: "Artist 3" }]), "#781D13", "the cover's colour, dark enough for white text");
  assert.equal(await fake.context.coverColor([]), null);
  fake.world.color = "#781D13";
  statsClick(fake.draw(), "Share");
  fake.drawn("popup:share");
  await settle();
  const story = fake.world.drawn.at(-1);
  assert.deepEqual([story.width, story.height], [1080, 1920]);
  assert.equal(story.items.filter((item) => item.image).length, 6);
  const written = story.items.filter((item) => item.text).map((item) => item.text);
  assert.equal(written.length, 8, "the total, 5 artists, the year and Ampify");
  assert.ok(written[6].includes(year));
  assert.ok(story.items.every((item) => (item.y ?? 0) + (item.height ?? 0) <= story.height && (item.x ?? 0) + item.width <= story.width), "inside the picture");
  assert.equal(story.background, "#781D13");

  assert.equal(fake.context.poster({ albums: [{ kind: "album", name: "None", artist: "" }], artists: [], listened: 1, period: "all" }, "square", "#000000")
    .items.filter((item) => "image" in item).length, 0, "an album without artwork is left out");
  fake.world.shape = "square";
  fake.drawn("popup:share");
  await settle();
  const square = fake.world.drawn.at(-1);
  assert.deepEqual([square.width, square.height, square.items.filter((item) => item.image).length], [1080, 1080, 3]);
});

test("listening-stats reads Apple Music's library again after a failure, once while pages open", async () => {
  const fake = statsAmpify({ effects: true });
  let reads = 0;
  fake.Ampify.library.tracks = () => (reads++, Promise.reject(new Error("no library")));
  fake.draw();
  fake.draw();
  assert.equal(reads, 1, "a page opened again while the library is read does not read it again");
  await settle();
  const shown = historyTexts(fake.draw());
  assert.ok(shown.some((text) => text.startsWith("Apple Music's library could not be read")), shown.join(" | "));
  assert.ok(!shown.some((text) => text.startsWith("Nothing yet")), "not the empty page of a new install");

  // Apple Music was still writing its library, or had none yet: the page opened later reads it.
  fake.Ampify.library.tracks = async () => [{ title: "Found", artist: "Artist", album: "Album", playCount: 4, durationMs: 60000 }];
  await settle();
  fake.draw();
  await settle();
  assert.ok(historyTexts(fake.draw()).includes("Found"));
});

test("listening-stats opens the page of the very song, never another one of the same name", async () => {
  const hit = (artistName, id) => ({
    trackName: "Capuche", artistName, collectionName: "Album " + id,
    artworkUrl100: `https://is1-ssl.mzstatic.com/image/thumb/${id}/100x100bb.jpg`,
    trackViewUrl: `https://music.apple.com/fr/album/a/${id}?i=1`, collectionViewUrl: `https://music.apple.com/fr/album/a/${id}`,
    artistViewUrl: `https://music.apple.com/fr/artist/b/${id}`,
  });
  const { world, context } = statsAmpify({ language: "fr", find: ({ name }) => (name === "Ninho" ? { artwork: "https://is1-ssl.mzstatic.com/n/600x600bb.jpg", url: "https://music.apple.com/fr/artist/ninho/1" } : null) });
  world.reply = () => ({ status: 200, text: JSON.stringify({ results: [hit("Someone Else", 7), hit("Zola & Ninho", 8)] }) });

  const found = await context.findOnAppleMusic({ kind: "song", name: "Capuche", artist: "Ninho" });
  assert.match(world.gets[0], /limit=25/);
  const plainCopy = (value) => JSON.parse(JSON.stringify(value));  // the script's objects come from another realm
  assert.deepEqual(plainCopy(found), {
    cover: "https://is1-ssl.mzstatic.com/image/thumb/8/600x600bb.jpg",
    song: "https://music.apple.com/fr/album/a/8?i=1",
    album: "https://music.apple.com/fr/album/a/8",
    artist: "https://music.apple.com/fr/artist/b/8",
  }, "the song by its artist, credited with another, and a sharp cover");
  assert.equal(await context.findOnAppleMusic({ kind: "song", name: "Capuche", artist: "Nobody" }), null,
    "no hit by that artist: no cover rather than another song's");
  assert.deepEqual(plainCopy(await context.findOnAppleMusic({ kind: "artist", name: "Ninho" })),
    { cover: "https://is1-ssl.mzstatic.com/n/600x600bb.jpg", song: "", album: "", artist: "https://music.apple.com/fr/artist/ninho/1" });
  assert.equal(await context.findOnAppleMusic({ kind: "artist", name: "Nobody" }), null);

  // The iTunes search never gives some albums, however famous: the catalog the list takes its covers from has them.
  world.find = ({ kind, name }) => ({ artwork: `https://is1-ssl.mzstatic.com/${kind}/600x600bb.jpg`, url: `https://music.apple.com/fr/${kind}/${name}/1${kind === "song" ? "?i=2" : ""}` });
  assert.deepEqual(plainCopy(await context.findOnAppleMusic({ kind: "album", name: "Currents", artist: "Tame" })),
    { cover: "https://is1-ssl.mzstatic.com/album/600x600bb.jpg", song: "", album: "https://music.apple.com/fr/album/Currents/1", artist: "https://music.apple.com/fr/artist/Tame/1" });
  assert.equal((await context.findOnAppleMusic({ kind: "song", name: "Halo", artist: "Tame" })).album, "https://music.apple.com/fr/song/Halo/1");
  world.reply = () => { throw new Error("no network"); };
  assert.ok((await context.findOnAppleMusic({ kind: "album", name: "Currents", artist: "Tame" })).cover, "nor when the search does not answer");
  const songs = [{ title: "Perfect", artist: "Ed Sheeran", album: "÷" }, { title: "Shape", artist: "Ed Sheeran", album: "+" }];
  assert.equal(context.songsOf({ kind: "album", name: "÷" }, songs).length, 1,
    "an album named with a sign only keeps its songs, and only its own");

  const day = new Date(2026, 10, 9).getTime();
  assert.deepEqual(plainCopy(context.datesOf([{ first: day, last: day + 5 }], { last: day + 9, added: 1 })),
    { first: day, added: 0, last: day + 9 });
  assert.deepEqual(plainCopy(context.datesOf([{}], { last: 0, added: day })), { first: 0, added: day, last: 0 },
    "counted before first listens were kept: the day it joined the library");
});

// ---- Play history ---------------------------------------------------------------------------------------------------

// Runs play-history with a player, a queue, an iTunes search and a page whose state can be set; every call that needs
// a permission checks it against the manifest.
function historyAmpify({ stored = new Map(), queue = [], replies = () => ({ status: 200, text: '{"results":[]}' }), language = "en", clock = Date } = {}) {
  const { manifest, source } = load("play-history");
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const world = { state: null, intervals: [], listeners: {}, entries: [], opened: [], gets: [], effects: [], states: new Map(), added: [], navigated: [], takes: true };
  const Ampify = {
    React: {
      h: (type, props, ...children) => ({ type, props: props ?? {}, children }),
      Fragment: "fragment",
      // The hooks of one draw, by their order: a setter changes what the next draw reads.
      useState: (v) => {
        const index = world.hook++;
        if (!world.states.has(index)) world.states.set(index, v);
        const set = (next) => world.states.set(index, typeof next === "function" ? next(world.states.get(index)) : next);
        return [world.states.get(index), set];
      },
      useEffect: (fn, deps) => world.effects.push(Object.assign(() => fn(), { deps })),
    },
    components: { Button: "Button", Card: "Card", Text: "Text", TextField: "TextField" },
    icons: { get: (name) => `<svg data-icon="${name}"/>` },
    i18n: fakeI18n(language),
    locale: "fr-FR",
    log: () => {},
    storage: {
      get: (key, fallback) => (need("storage"), stored.has(key) ? structuredClone(stored.get(key)) : fallback),
      set: (key, value) => (need("storage"), stored.set(key, structuredClone(value))),
      remove: (key) => (need("storage"), stored.delete(key)),
    },
    player: {
      state: () => (need("player.read"), world.state),
      on: (name, fn) => (world.listeners[name] = fn),
      queue: {
        list: () => (need("player.read"), { available: true, items: queue }),
        add: async (id, { position, library }) => (need("player.control"), world.added.push([id, position, ...(library ? ["library"] : [])]), world.takes),
      },
    },
    http: {
      get: (url, options = {}) => {
        need("network:" + new URL(url).host);
        world.gets.push(url);
        return Promise.resolve(replies(url, options.headers || {}));
      },
      open: (url) => (need("network:" + new URL(url).host), world.opened.push(url), true),
    },
    library: { artwork: async (id) => (need("player.read"), id === "CE79C44B65F9D11F" ? "C:\\Music\\artwork\\A1_sk1.png" : "") },
    uri: { build: (kind, id, { storefront }) => `https://music.apple.com/${storefront}/${kind}/_/${id}` },
    ui: { sidebar: { addItem: (item) => (need("ui.sidebar"), world.entries.push(item)) }, navigate: (path) => (world.navigated.push(path), world.states.clear()) },  // a page opened again starts over
    onStop: () => {},
  };
  const context = { Ampify, Date: clock, setInterval: (fn, ms) => world.intervals.push({ fn, ms }) - 1, clearInterval: () => {}, setTimeout: () => 0, clearTimeout: () => {} };
  runIn(source, context);
  const tick = (times = 1) => {
    for (let i = 0; i < times; i++) world.intervals.find((interval) => interval.ms === 5000).fn();
  };
  // The page drawn once, its function components expanded; the hooks start again at each draw.
  const expand = (node) => {
    if (!node || typeof node !== "object") return node;
    if (typeof node.type === "function") return expand(node.type({ ...node.props, children: node.children }));
    return { ...node, children: node.children.flat().map(expand) };
  };
  const draw = () => {
    need("ui.page");  // the app's page itself, drawn through render()
    world.effects = [];
    world.hook = 0;
    return expand(context.render());
  };
  return { manifest, context, world, stored, used, tick, draw };
}

const historyTexts = (node, out = []) => {
  if (!node || typeof node !== "object") return (typeof node === "string" && out.push(node), out);
  node.children.forEach((child) => historyTexts(child, out));
  return out;
};
const nodeCount = (node) => (!node || typeof node !== "object" ? 0 : 1 + node.children.reduce((sum, child) => sum + nodeCount(child), 0));
const findNodes = (node, test, out = []) => {
  if (!node || typeof node !== "object") return out;
  if (test(node)) out.push(node);
  node.children.forEach((child) => findNodes(child, test, out));
  return out;
};

// Runs `body` as on a PC in Paris at `iso`, near the night its clocks change.
function inParisAt(iso, body) {
  const zone = process.env.TZ;
  const now = Date.parse(iso);
  process.env.TZ = "Europe/Paris";
  try {
    body(class extends Date {
      static now() { return now; }
    });
  } finally {
    if (zone === undefined) delete process.env.TZ;
    else process.env.TZ = zone;
  }
}

test("listening-stats counts each day once on the evening the clocks go back", () => {
  inParisAt("2026-10-25T22:30:00Z", (clock) => {
    assert.equal(new Date(clock.now()).getHours(), 23, "the time zone is taken");
    const heard = { title: "Song", artist: "Artist", album: "Album", plays: 3, ms: 3 * 60000 };
    const stored = new Map([["days", { "2026-10-25": { songs: { a: heard } }, "2026-10-19": { songs: { b: { ...heard, title: "Older" } } } }]]);
    const texts = historyTexts(statsAmpify({ stored, clock, period: "week" }).draw());
    assert.ok(texts.includes("6 min"), "3 minutes today and 3 a week ago: " + texts.slice(0, 8).join(" | "));
    assert.ok(texts.includes("Older"), "the seventh day is in the week");
  });
});

test("listening-stats keeps the calendar of a year within it, and leaves it out when no day of it is known", () => {
  inParisAt("2027-01-05T12:00:00Z", (clock) => {
    const hours = Array.from({ length: 24 }, () => 60000);
    const song = { title: "Song", artist: "Artist", album: "Album", plays: 3, ms: 180000, first: 1, last: 2, years: { 2025: [1, 60000], 2026: [1, 60000], 2027: [1, 60000] } };
    const stored = new Map([["days", {}], ["all", { songs: { a: song }, hours }], ["years", { 2025: hours, 2026: hours, 2027: hours }],
                            ["totals", { "2026-01-02": 60000, "2026-12-30": 9000000, "2027-01-04": 120000 }]]);
    const fake = statsAmpify({ stored, clock, period: "2027" });
    const weeks = fake.context.calendarWeeks("2027");
    const days = weeks.flat().filter(Boolean);
    assert.deepEqual([weeks.length, days[0], weeks[0].indexOf("2027-01-01")], [26, "2027-01-01", 4], "a Friday, in the fifth row");
    assert.ok(days.every((day) => day.startsWith("2027")));
    const record = historyTexts(fake.draw()).find((text) => text.startsWith("Record"));
    assert.ok(record.includes("2 min"), "a day of this year, not the longer one before it: " + record);
    const past = fake.context.calendarWeeks("2026").flat().filter(Boolean);
    assert.deepEqual([past[0], past.at(-1)], ["2026-01-01", "2026-12-31"]);
    const drawings = (period) => statsNodes(statsAmpify({ stored, clock, period }).draw()).filter((node) => node.type === "icon" && node.props.icon.includes("<path")).length;
    assert.ok(drawings("2026") > drawings("2025"), "no calendar without a day");
  });
});

test("listening-stats counts as met only the artists heard, not those added to the library", async () => {
  const day = 86400000;
  const song = (artist, first) => ({ title: artist, artist, album: artist, plays: 1, ms: 60000, first, last: Date.now(), years: {} });
  const stored = new Map([["days", {}], ["totals", {}], ["years", {}],
                          ["all", { songs: { a: song("Old", Date.now() - 90 * day), b: song("New", Date.now() - 2 * day), c: song("Owned", Date.now() - day) } }]]);
  const track = (artist, added) => ({ title: artist, artist, album: artist, albumArtist: artist, playCount: 0, durationMs: 60000, addedAt: added, dateAdded: added });
  const fake = statsAmpify({ stored, period: "month", effects: true, tracks: [track("Never played", Date.now() - day), track("Owned", Date.now() - 200 * day)] });
  fake.draw();
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(fake.context.discoveries(), 1, "New alone");
});

test("play-history names yesterday right after the short day of the clock change", () => {
  inParisAt("2026-03-29T22:30:00Z", (clock) => {  // 00:30 on the 30th; the 29th had 23 hours
    const stored = new Map([["entries", [{ title: "Song", artist: "Artist", album: "", at: Date.parse("2026-03-29T10:00:00Z") }]]]);
    assert.ok(historyTexts(historyAmpify({ stored, clock }).draw()).includes("Yesterday"));
  });
});

test("play-history lists a song once it has played 10 seconds, each play on its own line, newest first", () => {
  const fake = historyAmpify();
  const { world, stored, tick } = fake;
  assert.equal(world.entries[0].label, "Play history");
  assert.equal(historyAmpify({ language: "fr" }).world.entries[0].label, "Historique d'écoute");
  const track = { id: "t-1", queueItemId: 11, title: "Lucid Dreams", artist: "Juice WRLD", album: "Goodbye" };
  world.state = { playing: true, positionMs: 0, track };
  tick();
  assert.equal(stored.get("entries"), undefined, "5 seconds: skipped at once, not a listen");
  tick();
  assert.equal(stored.get("entries").length, 1);
  tick(10);
  assert.equal(stored.get("entries").length, 1, "listed once per play");
  assert.deepEqual(Object.keys(stored.get("entries")[0]).sort(), ["album", "artist", "at", "title"]);

  world.state = { playing: false, positionMs: 60000, track: { ...track, queueItemId: 12, title: "Paused" } };
  tick(4);
  assert.equal(stored.get("entries").length, 1, "a paused song is not heard");

  // A station: the next song comes with a new queue entry.
  world.listeners.trackchange();
  world.state = { playing: true, positionMs: 0, track: { id: "t-2", queueItemId: 13, title: "Next", artist: "Someone" } };
  tick(2);
  assert.deepEqual(stored.get("entries").map((entry) => entry.title), ["Next", "Lucid Dreams"]);

  // Repeat one: back at its start without a track change, a new listen.
  world.state = { playing: true, positionMs: 150000, track: world.state.track };
  tick();
  world.state = { playing: true, positionMs: 2000, track: world.state.track };
  tick(2);
  assert.deepEqual(stored.get("entries").map((entry) => entry.title), ["Next", "Next", "Lucid Dreams"]);
});

test("play-history started again in the middle of a song it listed does not list it twice", () => {
  const song = { title: "Boss", artist: "Makala", album: "Chaos Kiss" };
  const stored = new Map([["entries", [{ ...song, at: Date.now() - 70000 }]]]);
  const fake = historyAmpify({ stored });  // an element restarts when one of Ampify's settings changes
  fake.world.state = { playing: true, positionMs: 80000, track: { id: "t-1", queueItemId: 5, ...song } };
  fake.tick(4);
  assert.equal(fake.stored.get("entries").length, 1);

  // The same song played again from its start, long after: a new listen.
  const later = historyAmpify({ stored: new Map([["entries", [{ ...song, at: Date.now() - 400000 }]]]) });
  later.world.state = { playing: true, positionMs: 0, track: { id: "t-1", queueItemId: 6, ...song } };
  later.tick(2);
  assert.equal(later.stored.get("entries").length, 2);
});

test("play-history keeps the catalog id of the queue's current song, never another one's", () => {
  const queue = [{ section: "history", title: "Old", catalogId: "1" }, { section: "current", title: "Lucid Dreams", catalogId: "1446390" }];
  const fake = historyAmpify({ queue });
  fake.world.state = { playing: true, positionMs: 0, track: { id: "t-1", queueItemId: 1, title: "Lucid Dreams", artist: "Juice WRLD" } };
  fake.tick(2);
  assert.equal(fake.stored.get("entries")[0].catalogId, "1446390");

  const other = historyAmpify({ queue });
  other.world.state = { playing: true, positionMs: 0, track: { id: "t-2", queueItemId: 2, title: "Another", artist: "X" } };
  other.tick(2);
  assert.equal(other.stored.get("entries")[0].catalogId, undefined, "the queue's current item is another song");
});

test("play-history gives a file of one's own its cover and its button, on the lines before too", async () => {
  const file = { title: "Telekinesis", artist: "Travis Scott", album: "Utopia" };
  const before = [{ ...file, at: 5 }, { ...file, album: "Live", at: 4 }, { ...file, at: 3, cover: "https://x.mzstatic.com/a.jpg" },
                  { ...file, at: 2, cover: "C:\\OldPC\\artwork\\A1_sk1.png" }];
  const queue = [{ section: "current", title: file.title, catalogId: "", libraryId: "CE79C44B65F9D11F" }];
  const fake = historyAmpify({ queue, stored: new Map([["entries", before]]) });
  fake.world.state = { playing: true, positionMs: 0, track: { id: "t-1", queueItemId: 1, ...file } };
  fake.tick(2);
  await settle();
  const [played, same, other, covered, moved] = fake.stored.get("entries");
  assert.equal(played.cover, "C:\\Music\\artwork\\A1_sk1.png");
  assert.deepEqual([same.cover, same.libraryId], [played.cover, "CE79C44B65F9D11F"]);
  assert.deepEqual([other.cover, other.libraryId], [undefined, undefined], "another album is another song");
  assert.equal(covered.cover, "https://x.mzstatic.com/a.jpg", "the cover it had stays");
  assert.equal(moved.cover, played.cover, "a file of another PC gives way to the one just found");
  findNodes(fake.draw(), (node) => node.type === "Button" && node.props.icon)[0].props.onClick();
  await settle();
  assert.deepEqual(fake.world.added, [["CE79C44B65F9D11F", "next", "library"]]);
});

const historyEntries = () => new Map([["entries", [
  { title: "Capuche", artist: "Ninho", album: "A", at: 3000 },
  { title: "Lucid Dreams", artist: "Juice WRLD", album: "B", at: 2000, catalogId: "42" },
]]]);
const historyFlush = async () => {
  for (let i = 0; i < 10; i++) await settle();
};

test("play-history finds covers in the iTunes search when the web player gives no token, and opens them", async () => {
  const hit = (trackName, artistName, trackId) => ({
    wrapperType: "track", trackName, artistName, trackId,
    artworkUrl100: `https://is1-ssl.mzstatic.com/image/thumb/${trackId}/100x100bb.jpg`,
    trackViewUrl: `https://music.apple.com/fr/album/a/1?i=${trackId}`,
  });
  const replies = (url) => (url.startsWith("https://music.apple.com/") ? { status: 0, text: "" } : {
    status: 200,
    text: JSON.stringify({ results: url.includes("lookup?id=42") ? [hit("Lucid Dreams", "Juice WRLD", 42)]
      : [hit("Capuche", "Someone Else", 7), hit("Capuche", "Zola & Ninho", 8)] }),
  });
  const fake = historyAmpify({ stored: historyEntries(), replies });
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  const searches = fake.world.gets.filter((url) => url.startsWith("https://itunes.apple.com/"));
  assert.equal(fake.world.gets.filter((url) => url.startsWith("https://music.apple.com/")).length, 1, "the page read once");
  assert.ok(searches.length === 2 && searches.every((url) => url.includes("country=fr")), "the store of the Windows region");
  const [capuche, lucid] = fake.stored.get("entries");
  assert.equal(capuche.link, "https://music.apple.com/fr/album/a/1?i=8", "the song by its artist, credited with another");
  assert.equal(capuche.cover, "https://is1-ssl.mzstatic.com/image/thumb/8/120x120bb.jpg");
  assert.equal(lucid.link, "https://music.apple.com/fr/album/a/1?i=42");

  const page = fake.draw();
  findNodes(page, (node) => node.type === "Card")[0].props.onClick();
  assert.deepEqual(fake.world.opened, ["https://music.apple.com/fr/album/a/1?i=8"]);
  const asked = fake.world.gets.length;
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  assert.equal(fake.world.gets.length, asked, "asked once per start");
});

test("play-history asks Apple Music's catalog with the web player's token, the iTunes search when it fails", async () => {
  const headers = [];
  const song = (id, name, artistName) => ({
    id: String(id),
    attributes: { name, artistName, url: `https://music.apple.com/fr/album/x/1?i=${id}`,
                  artwork: { url: `https://is1-ssl.mzstatic.com/image/thumb/${id}/{w}x{h}bb.jpg` } },
  });
  const replies = (url, sent) => {
    if (url === "https://music.apple.com/us/search") return { status: 200, text: '<script src="/assets/index~a1-b2.js">' };
    if (url.startsWith("https://music.apple.com/assets/")) return { status: 200, text: 'x="eyJhbGc.eyJpc3M.sig-1"' };
    if (url.startsWith("https://amp-api.music.apple.com/")) {
      headers.push(sent);
      if (url.includes("/songs/42")) return { status: 500, text: "" };
      return { status: 200, text: JSON.stringify({ results: { songs: { data: [song(7, "Capuche", "Other"), song(8, "Capuche", "Ninho")] } } }) };
    }
    return { status: 200, text: JSON.stringify({ results: [{ trackName: "Lucid Dreams", artistName: "Juice WRLD", trackId: 42,
      artworkUrl100: "https://is1-ssl.mzstatic.com/image/thumb/42/100x100bb.jpg", trackViewUrl: "https://music.apple.com/fr/album/b/2?i=42" }] }) };
  };
  const fake = historyAmpify({ stored: historyEntries(), replies });
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  assert.equal(fake.world.gets.filter((url) => url === "https://music.apple.com/us/search").length, 1, "one read of the token for both");
  assert.ok(fake.world.gets.some((url) => url.startsWith("https://amp-api.music.apple.com/v1/catalog/fr/search?types=songs")));
  assert.deepEqual({ ...headers[0] }, { Authorization: "Bearer eyJhbGc.eyJpc3M.sig-1", Origin: "https://music.apple.com" });
  const [capuche, lucid] = fake.stored.get("entries");
  assert.equal(capuche.cover, "https://is1-ssl.mzstatic.com/image/thumb/8/120x120bb.jpg");
  assert.equal(capuche.link, "https://music.apple.com/fr/album/x/1?i=8");
  assert.equal(lucid.link, "https://music.apple.com/fr/album/b/2?i=42", "the catalog failed: the iTunes lookup");
  assert.equal(fake.stored.get("webToken").token, "eyJhbGc.eyJpc3M.sig-1", "kept for the next pages");

  fake.world.state = { playing: true, positionMs: 0, track: { id: "t-9", queueItemId: 9, title: "New", artist: "Someone" } };
  fake.tick(2);
  findNodes(fake.draw(), (node) => node.type === "Card")[1].props.onClick();
  findNodes(fake.draw(), (node) => node.type === "Button" && node.props.icon)[0].props.onClick();
  assert.deepEqual([...fake.used].sort(), [...fake.manifest.permissions].sort(), "exactly the permissions it declares");
});

test("play-history looks for the cover of a new play while its page is open, its list already full", () => {
  const full = Array.from({ length: 1000 }, (_, i) => ({ title: "Song " + i, artist: "Artist", album: "Album", at: 1000000 - i }));
  const fake = historyAmpify({ stored: new Map([["entries", full]]) });
  const watched = () => (fake.draw(), JSON.stringify(fake.world.effects.map((effect) => effect.deps)));
  const before = watched();
  assert.equal(watched(), before, "nothing played, nothing asked");
  fake.world.state = { playing: true, positionMs: 0, track: { id: "t-1", queueItemId: 11, title: "New", artist: "Artist", album: "Album" } };
  fake.tick(4);
  assert.equal(fake.stored.get("entries")[0].title, "New");
  assert.notEqual(watched(), before);
});

test("play-history asks again for the covers it looked for without a network", async () => {
  let online = false;
  const replies = (url) => {
    if (!online) return { status: 0, text: "" };
    if (url.startsWith("https://music.apple.com/")) return { status: 200, text: "" };  // a page without the script
    return { status: 200, text: JSON.stringify({ results: [{ trackName: "Capuche", artistName: "Ninho", trackId: 8,
      artworkUrl100: "https://is1-ssl.mzstatic.com/image/thumb/8/100x100bb.jpg", trackViewUrl: "https://music.apple.com/fr/album/a/1?i=8" }] }) };
  };
  const fake = historyAmpify({ stored: historyEntries(), replies });
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  assert.equal(fake.stored.get("entries")[0].cover, undefined);
  online = true;  // the page opened again
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  assert.equal(fake.stored.get("entries")[0].cover, "https://is1-ssl.mzstatic.com/image/thumb/8/120x120bb.jpg");
});

test("play-history takes the cover of the very album when the song came out more than once", async () => {
  const song = (id, album) => ({
    id: String(id),
    attributes: { name: "Capuche", artistName: "Ninho", albumName: album, url: `https://music.apple.com/fr/album/x/1?i=${id}`,
                  artwork: { url: `https://is1-ssl.mzstatic.com/image/thumb/${id}/{w}x{h}bb.jpg` } },
  });
  const replies = (url) => {
    if (url === "https://music.apple.com/us/search") return { status: 200, text: '<script src="/assets/index~a1-b2.js">' };
    if (url.startsWith("https://music.apple.com/assets/")) return { status: 200, text: 'x="eyJhbGc.eyJpc3M.sig-1"' };
    return { status: 200, text: JSON.stringify({ results: { songs: { data: [song(7, "Capuche - Single"), song(8, "A")] } } }) };
  };
  const fake = historyAmpify({ stored: new Map([["entries", [{ title: "Capuche", artist: "Ninho", album: "A", at: 3000 }]]]), replies });
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  assert.equal(fake.stored.get("entries")[0].cover, "https://is1-ssl.mzstatic.com/image/thumb/8/120x120bb.jpg");
});

test("play-history writes its list once for all the covers of a page", async () => {
  const entries = Array.from({ length: 22 }, (_, i) => ({ title: "Song " + i, artist: "A", album: "", at: 5000 - i, catalogId: String(100 + i) }));
  let writes = 0;
  const stored = new (class extends Map {
    set(key, value) {
      if (key === "entries") writes++;
      return super.set(key, value);
    }
  })();
  stored.set("entries", entries);
  writes = 0;
  const replies = (url) => {
    const id = (/lookup\?id=(\d+)/.exec(url) || [])[1];
    return { status: 200, text: id ? JSON.stringify({ results: [{ trackName: "x", trackId: Number(id), artworkUrl100: "https://is1-ssl.mzstatic.com/100x100bb.jpg",
                                                                  trackViewUrl: "https://music.apple.com/us/album/x/1?i=" + id }] }) : "" };
  };
  const fake = historyAmpify({ stored, replies });
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  for (let i = 0; i < 40; i++) await historyFlush();
  assert.ok(stored.get("entries").every((entry) => entry.cover && entry.link));
  assert.equal(writes, 1);
});

test("play-history does not ask again in the same start for a song no search finds", async () => {
  const fake = historyAmpify({ stored: historyEntries() });  // no token, and no hit in the iTunes search
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  const asked = fake.world.gets.length;
  assert.ok(asked > 0);
  fake.draw();
  fake.world.effects.forEach((effect) => effect());
  await historyFlush();
  assert.equal(fake.world.gets.length, asked, "asked once per start");
  assert.equal(fake.stored.get("entries")[0].cover, undefined);
});

test("play-history shows a page of 22 lines under their day, under 300 nodes, and clears only on a second click", (t) => {
  t.mock.timers.enable({ apis: ["Date"], now: new Date(2026, 11, 30, 12) });  // late at night, today fills the first page
  const now = Date.now();
  const entries = Array.from({ length: 1000 }, (_, i) => ({ title: "Song " + i, artist: "Artist", album: "Album", at: now - i * 3600000 }));
  const fake = historyAmpify({ stored: new Map([["entries", entries]]) });
  let page = fake.draw();
  assert.ok(nodeCount(page) < 300, "the interface takes 300 nodes at most");
  let texts = historyTexts(page);
  assert.ok(texts.includes("Today") && texts.includes("Song 0") && texts.includes("Song 21") && !texts.includes("Song 22"));
  assert.ok(texts.includes("1–22 of 1,000"));
  assert.ok(texts.includes("24 plays"), "a day says how many songs it has, on the next page too");
  const button = (label) => findNodes(page, (node) => node.type === "Button" && node.props.label === label)[0];
  assert.equal(button("Newer").props.disabled, true);
  button("Older").props.onClick();
  page = fake.draw();
  texts = historyTexts(page);
  assert.ok(texts.includes("Song 22") && texts.includes("23–44 of 1,000"));
  assert.deepEqual(fake.world.navigated, ["/play-history"], "from the top of the page");
  findNodes(page, (node) => node.type === "TextField")[0].props.onChange("song 9");
  page = fake.draw();
  button("Older").props.onClick();
  page = fake.draw();
  assert.ok(historyTexts(page).includes("23–44 of 271"), "in what was searched");
  findNodes(page, (node) => node.type === "TextField")[0].props.onChange("");
  page = fake.draw();

  button("Clear the history").props.onClick();
  page = fake.draw();
  assert.equal(fake.stored.get("entries").length, 1000, "the first click only asks");
  button("Click again to clear").props.onClick();
  assert.deepEqual(fake.stored.get("entries"), []);
  page = fake.draw();
  assert.ok(historyTexts(page).some((text) => text.startsWith("Nothing yet")));
  button("Undo").props.onClick();
  assert.deepEqual(fake.stored.get("entries"), entries);
  page = fake.draw();
  assert.ok(button("Clear the history") && !button("Undo"));
});

// ---- Sleep timer and keyboard shortcuts ---------------------------------------------------------------------------

// Ampify.keyboard.bind, which throws for a shortcut that another program holds (`taken`).
const bindIn = (world, taken, need) => (keys, fn) => {
  need("ui.keyboard");
  if (taken.includes(keys)) throw new Error("shortcut not available: " + keys);
  world.bindings.set(keys, fn);
};

// What Ampify.config.get gives an element: the value set, else the manifest's default.
const configOf = (manifest, config) => ({
  get: (key, fallback) => (key in config ? config[key]
    : fallback ?? (manifest.settings ?? []).find((setting) => setting.key === key)?.default),
});

function keyboardSkip({ config = {}, taken = [] } = {}) {
  const { manifest, source } = load("keyboard-skip");
  const granted = new Set(manifest.permissions);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const world = { commands: [], logs: [], bindings: new Map(), used, manifest };
  const command = (name, ...permissions) => () => (permissions.forEach(need), world.commands.push(name), true);
  const Ampify = {
    log: (message) => world.logs.push(String(message)),
    config: configOf(manifest, config),
    player: {
      ...Object.fromEntries(["next", "previous", "toggle"].map((name) => [name, command(name, "player.control")])),
      // These read the volume first.
      ...Object.fromEntries(["increaseVolume", "decreaseVolume", "toggleMute"]
        .map((name) => [name, command(name, "player.read", "player.control")])),
    },
    ui: { miniPlayer: { toggle: command("miniPlayer", "ui.fullscreen") } },
    keyboard: { bind: bindIn(world, taken, need) },
  };
  runIn(source, { Ampify });
  return world;
}

const HOUR = 3600 * 1000;

// The sleep timer against a clock: run(ms) moves the time and the song on, half a second at a step.
function sleepTimer({ config = {}, state = { playing: true, positionMs: 0, durationMs: 200_000, track: { id: "a" } }, volume = 0.8 } = {}) {
  const { manifest, source } = load("sleep-timer");
  const granted = new Set(manifest.permissions);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const react = fakeReact();
  const { h } = react.React;
  const world = { now: 1_700_000_000_000, state, volume, volumes: [], pauses: 0, deaf: false, rate: 1, notes: [], logs: [], stops: [],
                  intervals: new Map(), buttons: [], label: "", active: false, used, manifest };
  const close = () => react.mount(() => null);
  const Ampify = {
    log: (message) => world.logs.push(String(message)),
    onStop: (fn) => world.stops.push(fn),
    config: configOf(manifest, config),
    i18n: fakeI18n("en"),
    React: react.React,
    ReactDOM: { createRoot: () => ({ render: (tree) => (need("ui.popup"), react.mount(() => tree)), unmount: close }) },
    components: Object.fromEntries(["Button", "Grid", "Text"].map((name) => [name, (props) => h(name.toLowerCase(), props, props.children)])),
    notify: (note) => (need("notifications"), world.notes.push({ ...note })),
    audio: { volume: () => (need("player.read"), world.volume) },
    player: {
      state: () => (need("player.read"), structuredClone(world.state)),
      rate: () => (need("player.read"), world.rate),
      pause: () => (need("player.control"), world.pauses++, world.deaf || (world.state.playing = false), true),
      setVolume: (value) => (need("player.control"), world.volumes.push(value), world.volume = value, true),
      formatTime: (ms) => Math.floor(ms / 60_000) + ":" + String(Math.floor(ms / 1000) % 60).padStart(2, "0"),
    },
    ui: {
      popup: { close: () => (need("ui.popup"), close()) },
      playbar: { addButton: (button) => (need("ui.playbar"), world.label = button.label, world.buttons.push(button)) },
      setLabel: (id, label) => (need("ui.playbar"), world.label = label),
      setActive: (id, on) => (need("ui.playbar"), world.active = on),
    },
  };
  let timers = 0;
  runIn(source, {
    Ampify,
    Date: class extends Date { static now() { return world.now; } },
    setInterval: (fn) => (world.intervals.set(++timers, fn), timers),
    clearInterval: (id) => world.intervals.delete(id),
  });
  const run = (ms) => {
    for (let passed = 0; passed < ms; passed += 500) {
      world.now += 500;
      if (world.state.playing) world.state.positionMs += 500 * world.rate;
      for (const fn of [...world.intervals.values()]) fn();
    }
  };
  const open = () => world.buttons[0].onClick();
  const press = (label) => {
    const found = allNodes(react.page.tree).find((node) => node.type === "button" && node.label === label);
    assert.ok(found, "no button " + label);
    found.onClick();
  };
  const choose = (label) => { open(); press(label); };
  const texts = () => allNodes(react.page.tree ?? "").filter((node) => node.type === "text").map((node) => node.text);
  return { world, run, open, press, choose, texts, react };
}

test("sleep-timer waits for a choice, then shows the time left, fades out, pauses and gives the volume back", () => {
  const { world, run, choose, open, texts, react } = sleepTimer({ state: { playing: true, positionMs: 0, durationMs: 9 * HOUR, track: { id: "a" } } });
  assert.equal(world.intervals.size, 0, "nothing runs until it is asked");
  choose("15 min");
  assert.equal(react.page.tree, undefined, "the choice closes the menu");
  assert.equal(world.label, "Sleep timer · 15 min");
  assert.equal(world.active, true);
  run(5 * 60_000);
  assert.equal(world.label, "Sleep timer · 10 min");
  open();
  assert.deepEqual(texts(), ["The music pauses in 10:00"]);
  run(1000);
  assert.deepEqual(texts(), ["The music pauses in 9:59"], "the open menu counts down");
  run(10 * 60_000 - 1000 - 20_500);
  assert.deepEqual(world.volumes, [], "full volume until the last seconds");
  run(20_000);
  assert.ok(world.volumes.length > 30 && world.volumes.every((value, i, all) => i === 0 || value < all[i - 1]), "down at each step");
  assert.ok(world.volume < 0.04, "at the bottom of Apple's slider");
  assert.equal(world.pauses, 0);
  run(500);
  assert.equal(world.pauses, 1);
  assert.ok(world.volume < 0.04, "still low while the player pauses");
  run(500);
  assert.equal(world.volume, 0.8);
  assert.equal(world.active, false);
  assert.equal(world.label, "Sleep timer");
  assert.equal(world.intervals.size, 0);
  assert.deepEqual(world.notes, [], "no sound once asleep: the person asked for this pause");
});

test("sleep-timer is heard until its last second at a low volume too", () => {
  const { world, run, choose } = sleepTimer({ state: { playing: true, positionMs: 0, durationMs: 9 * HOUR, track: { id: "a" } } });
  world.volume = 0.2;
  choose("15 min");
  run(15 * 60_000 - 1000);
  assert.ok(world.volume > 10 ** (-30 / 20) && world.volume < 0.05, "above the bottom of Apple's slider: " + world.volume);
});

const longSong = () => ({ playing: true, positionMs: 0, durationMs: 9 * HOUR, track: { id: "a" } });

test("sleep-timer gives the volume back when it is turned off, given more time or stopped during the fade", () => {
  for (const end of ["Turn off", "+15 min", "stop"]) {
    const { world, run, choose, open, press } = sleepTimer({ state: longSong() });
    choose("15 min");
    run(15 * 60_000 - 10_000);
    assert.ok(world.volume < 0.4, "in the fade");
    if (end === "stop") {
      world.stops.forEach((fn) => fn());
    } else {
      open();
      press(end);
    }
    assert.equal(world.volume, 0.8, end);
    if (end !== "+15 min") continue;
    assert.equal(world.label, "Sleep timer · 16 min", "ten seconds and a quarter of an hour");
    run(15 * 60_000 - 11_000);
    assert.equal(world.volume, 0.8);
    run(22_000);
    assert.equal(world.pauses, 1);
  }
});

test("sleep-timer stops at a pause made by hand during the fade, not at the gap between two songs", () => {
  const { world, run, choose } = sleepTimer({ state: longSong() });
  choose("15 min");
  run(15 * 60_000 - 10_000);
  world.state.playing = false;
  run(1000);
  world.state.playing = true;  // the next song
  run(1000);
  assert.equal(world.active, true);
  world.state.playing = false;
  run(2000);
  assert.equal(world.active, false);
  assert.equal(world.volume, 0.8);
  assert.equal(world.pauses, 0);
});

test("sleep-timer pauses just before the end of the song, at any speed", () => {
  for (const rate of [1, 2]) {
    const { world, run, choose, open, texts } = sleepTimer();
    world.rate = rate;
    choose("At the end of this song");
    assert.equal(world.label, "Sleep timer · At the end of this song");
    open();
    assert.deepEqual(texts(), ["The music pauses in " + (rate === 1 ? "3:20" : "1:40")]);
    run(200_000 / rate - 1500);
    assert.equal(world.pauses, 0);
    assert.ok(world.volume < 0.1);
    run(1500);
    assert.equal(world.pauses, 1);
    assert.ok(world.state.positionMs < 200_000, "the next song is not heard");
    assert.equal(world.volume, 0.8);
  }
});

test("sleep-timer follows a skipped song, and ends with one that AutoMix leaves early", () => {
  const { world, run, choose } = sleepTimer();
  choose("At the end of this song");
  run(60_000);
  world.state = { playing: true, positionMs: 0, durationMs: 100_000, track: { id: "b" } };  // skipped
  run(70_000);
  assert.equal(world.pauses, 0);
  assert.equal(world.active, true);
  run(5_000);  // 25 s left
  world.state = { playing: true, positionMs: 0, durationMs: 100_000, track: { id: "c" } };  // mixed in
  run(10_000);
  assert.ok(world.volume < 0.4 && world.pauses === 0, "the next song fades out");
  run(11_000);
  assert.equal(world.pauses, 1);
  assert.equal(world.volume, 0.8);
});

test("sleep-timer goes back to full volume when the song is moved back during its fade", () => {
  const { world, run, choose } = sleepTimer();
  choose("At the end of this song");
  run(190_000);
  assert.ok(world.volume < 0.4);
  world.state.positionMs = 10_000;
  run(500);
  assert.equal(world.volume, 0.8);
  assert.equal(world.active, true);
});

test("sleep-timer starts by itself when asked to, with the duration set before, and says so", () => {
  const quiet = sleepTimer({ config: { minutes: 20 } });
  assert.equal(quiet.world.active, false, "off unless asked");
  assert.deepEqual(quiet.world.notes, []);
  quiet.open();
  quiet.press("20 min");  // the duration of the setting is among the others
  assert.equal(quiet.world.label, "Sleep timer · 20 min");

  const { world, run } = sleepTimer({ config: { minutes: 20, "auto-start": true }, state: longSong() });
  assert.deepEqual(world.notes, [{ title: "Sleep timer", text: "The music pauses in 20 min. Change it with the moon in the playback bar." }]);
  run(20 * 60_000 + 1000);
  assert.equal(world.pauses, 1);
  assert.deepEqual(world.notes.at(-1), { title: "Sleep timer", text: "Playback is paused." });
  assert.deepEqual([...world.used].sort(), declared(world.manifest).filter((permission) => permission !== "ui.popup"));
});

test("sleep-timer pauses without a fade when the volume is not known, and gives up on a player that does not pause", () => {
  const { world, run, choose } = sleepTimer({ volume: null, state: longSong() });
  choose("15 min");
  world.deaf = true;
  run(15 * 60_000 + 10_000);
  assert.deepEqual(world.volumes, []);
  assert.equal(world.pauses, 10);
  assert.equal(world.active, false);
  assert.deepEqual(world.logs, ["Apple Music did not pause"]);
});

test("keyboard-skip changes track with today's two shortcuts, and leaves the others off", () => {
  const world = keyboardSkip();
  assert.deepEqual([...world.bindings.keys()].sort(), ["Ctrl+Alt+Left", "Ctrl+Alt+Right"]);
  world.bindings.get("Ctrl+Alt+Right")();
  world.bindings.get("Ctrl+Alt+Left")();
  assert.deepEqual(world.commands, ["next", "previous"]);
});

test("keyboard-skip binds the keys chosen in its settings, and nothing for an emptied one", () => {
  const world = keyboardSkip({ config: { next: "", previous: "F7", "play-pause": "F8", "volume-up": "Ctrl+Up", "volume-down": "Ctrl+Down",
                                         mute: "Ctrl+M", "mini-player": "Alt+P" } });
  for (const run of world.bindings.values()) run();
  assert.deepEqual([...world.bindings.keys()], ["F7", "F8", "Ctrl+Up", "Ctrl+Down", "Ctrl+M", "Alt+P"]);
  assert.deepEqual(world.commands, ["previous", "toggle", "increaseVolume", "decreaseVolume", "toggleMute", "miniPlayer"]);
  assert.deepEqual([...world.used].sort(), declared(world.manifest), "exactly the permissions it declares");
});

// copy-link: a context entry kept to songs, albums and playlists, and a shortcut, both copying to the clipboard.
function copyLinkAmpify({ state = { track: null, positionMs: 0 }, language = "en", taken = [] } = {}) {
  const { manifest, source } = load("copy-link");
  const granted = new Set(manifest.permissions ?? []);
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const world = { copied: [], entries: [], bindings: new Map() };
  const Ampify = {
    i18n: fakeI18n(language),
    ui: { menu: { addItem: (where, entry) => (need("ui.menu"), world.entries.push({ where, ...entry })) } },
    log: () => {},
    keyboard: { bind: bindIn(world, taken, need) },
    clipboard: { copy: (text) => (need("clipboard.write"), world.copied.push(text), true) },
    uri: { build: (kind, id) => `https://music.apple.com/us/${kind}/_/${id}` },
    player: {
      state: () => (need("player.read"), state),
      formatTime: (ms) => `${Math.floor(ms / 60000)}:${String(Math.floor(ms / 1000) % 60).padStart(2, "0")}`,
    },
  };
  runIn(source, { Ampify });
  return world;
}

test("copy-link copies an item's link from its menu, or its name without a catalog id", () => {
  const world = copyLinkAmpify({ language: "fr" });
  assert.equal(world.entries.length, 1);
  const [entry] = world.entries;
  assert.equal(entry.where, "context");
  assert.equal(entry.label, "Copier le lien");
  assert.deepEqual([...entry.kinds], ["song", "album", "playlist"]);
  entry.onClick({ title: "Album", item: { kind: "album", id: "123" } });
  entry.onClick({ title: "My song", item: { kind: "song" } });
  entry.onClick({ title: "Untold" });
  assert.deepEqual(world.copied, ["https://music.apple.com/us/album/_/123", "My song", "Untold"]);
});

// Ampify stops an element whose script throws while it starts: a shortcut another program holds must not do that.
test("copy-link keeps its menu entry when another program holds its shortcut", () => {
  const world = copyLinkAmpify({ taken: ["Ctrl+Alt+C"] });
  assert.equal(world.entries.length, 1);
});

test("keyboard-skip keeps one shortcut when another program holds the other", () => {
  const world = keyboardSkip({ taken: ["Ctrl+Alt+Right"] });
  assert.deepEqual([...world.bindings.keys()], ["Ctrl+Alt+Left"]);
  assert.deepEqual(world.logs, ["next: shortcut not available: Ctrl+Alt+Right"]);
});

test("copy-link copies what plays now with its time, and nothing without a track", () => {
  const playing = copyLinkAmpify({ state: { track: { title: "Song", artist: "Artist" }, positionMs: 83_000 } });
  playing.bindings.get("Ctrl+Alt+C")();
  assert.deepEqual(playing.copied, ["Song - Artist (1:23)"]);
  const untagged = copyLinkAmpify({ state: { track: { title: "Demo", artist: "" }, positionMs: 0 } });
  untagged.bindings.get("Ctrl+Alt+C")();
  assert.deepEqual(untagged.copied, ["Demo (0:00)"], "a file without an artist leaves no dangling dash");
  const idle = copyLinkAmpify();
  idle.bindings.get("Ctrl+Alt+C")();
  assert.deepEqual(idle.copied, []);
});

// A small stand-in for Ampify.React: function components render depth-first with their hooks kept by their place in
// the tree, a state change renders the whole page again, and host elements come out as plain nodes. An effect's
// cleanup runs when its component is no longer drawn.
function fakeReact() {
  const slots = new Map();
  const mounted = new Set();
  const cleanups = new Map();
  const page = { tree: null, render: null };
  let current = null;
  const flat = (children) => children.flat(Infinity).filter((child) => child !== null && child !== undefined && child !== false);
  const h = (type, props, ...children) => ({ type, props: props || {}, children: flat(children) });
  const slot = () => {
    const name = current.place + "#" + current.index++;
    current.seen.add(name);
    return name;
  };
  const draw = () => {
    const effects = [];
    const seen = new Set();
    const expand = (node, place) => {
      if (node === null || node === undefined || node === false) return [];
      if (typeof node !== "object") return [String(node)];
      if (Array.isArray(node)) return node.flatMap((child, index) => expand(child, place + "." + index));
      const here = place + "/" + (node.props.key ?? (typeof node.type === "function" ? node.type.name : node.type));
      if (typeof node.type === "function") {
        current = { place: here, index: 0, effects, seen };
        return expand(node.type({ ...node.props, children: node.children }), here);
      }
      const children = node.children.flatMap((child, index) => expand(child, here + "." + index));
      return [{ type: node.type, ...node.props, children }];
    };
    page.tree = expand(page.render(), "")[0];
    // What did not render this time is unmounted: its state starts afresh next time.
    for (const name of Array.from(slots.keys())) if (!seen.has(name)) slots.delete(name);
    for (const name of Array.from(mounted)) {
      if (seen.has(name)) continue;
      mounted.delete(name);
      const cleanup = cleanups.get(name);
      cleanups.delete(name);
      if (typeof cleanup === "function") cleanup();
    }
    effects.forEach(({ name, effect }) => cleanups.set(name, effect()));
  };
  const useState = (initial) => {
    const name = slot();
    if (!slots.has(name)) slots.set(name, typeof initial === "function" ? initial() : initial);
    return [slots.get(name), (value) => {
      slots.set(name, typeof value === "function" ? value(slots.get(name)) : value);
      draw();
    }];
  };
  const useEffect = (effect) => {
    const name = slot();
    if (mounted.has(name)) return;
    mounted.add(name);
    current.effects.push({ name, effect });
  };
  const mount = (render) => {
    page.render = render;
    draw();
  };
  // Contexts keep their default value: the pages tested here give no other one.
  const createContext = (value) => ({ value, Provider: (props) => props.children });
  const useContext = (context) => context.value;
  return { React: { h, useState, useEffect, createContext, useContext }, mount, page };
}

const marketEntry = (id, kind, permissions = [], version = "1.0.0") => ({
  id, kind, version, permissions, name: id[0].toUpperCase() + id.slice(1), author: "Shirowwww",
  description: `Test ${id}.`, tags: [],
});
const marketCopy = (id, kind, permissions = [], extra = {}) =>
  ({ ...marketEntry(id, kind, permissions), valid: true, enabled: false, ...extra });

// The Marketplace against a fake ampify: each command changes the state `market --json` gives back, as the real one.
// Its pages open as the kernel opens them: navigating mounts the page anew, and back() is the arrow of the page header.
function fakeMarketplace({ catalog = [], installed = [], theme = "", failures = {}, language = "en", readmes = {},
                           fresh = [], bothPages = false, answer = null, held = null, stored = new Map() } = {}) {
  const react = fakeReact();
  // answer: what `market --json` prints instead of the state. held: the commands wait there, each one a function that
  // lets it end.
  const world = { state: { catalogOk: true, catalog, installed, theme, scheme: "", new: fresh }, commands: [], reads: [],
                  marketError: "", route: "/marketplace", routes: [], readings: 0, answer, held, kernelTheme: theme, everyFew: new Map() };
  const pages = {};
  const history = [];
  const show = (path) => {
    world.route = path;
    react.mount(pages[path]);
  };
  const copyOf = (id) => world.state.installed.find((item) => item.id === id);
  const apply = {
    install: ([id]) => world.state.installed.push(marketCopy(id, "", [], catalog.find((entry) => entry.id === id))),
    update: ([id]) => Object.assign(copyOf(id), catalog.find((entry) => entry.id === id)),
    remove: ([id]) => { world.state.installed = world.state.installed.filter((item) => item.id !== id); },
    extension: ([action, id]) => { copyOf(id).enabled = action === "enable"; },
    snippet: ([action, id]) => { copyOf(id).enabled = action === "enable"; },
    app: ([action, id]) => { copyOf(id).enabled = action === "enable"; },
    theme: ([action, id, , scheme]) => Object.assign(world.state, { theme: action === "set" ? id : "", scheme: scheme || "" }),
    settings: ([, id, key, value]) => { copyOf(id).settings.find((setting) => setting.key === key).value = value; },
  };
  const h = react.React.h;
  const ampify = {
    React: react.React,
    activeTheme: () => world.kernelTheme || null,
    components: {
      Card: (props) => h("card", props, props.children),
      Button: (props) => h("button", props),
      ButtonPrimary: (props) => h("button", { ...props, variant: "accent" }),
      ButtonTertiary: (props) => h("button", { ...props, variant: "tertiary" }),
      Dropdown: (props) => h("dropdown", props),
      TextField: (props) => h("textfield", props),
      Slider: (props) => h("slider", props),
      Toggle: (props) => h("toggle", props),
      Text: (props) => h("text", { ...props, text: props.children.join("") }),
    },
    // As src/core/base/shortcut.cpp, for the letters alone.
    keyboard: { normalize: (keys) => (/^ctrl\+[a-z]$/i.test(keys) ? "Ctrl+" + keys.at(-1).toUpperCase() : null) },
    kit: {
      run: (args) => {
        const command = args.join(" ");
        if (command === "market --json") {
          world.readings += 1;
          const printed = { code: 0, out: world.answer ?? JSON.stringify(world.state), err: world.marketError };
          return world.held ? new Promise((resolve) => world.held.push({ command, end: () => resolve(printed) })) : Promise.resolve(printed);
        }
        if (world.held && args[0] !== "market") {
          world.commands.push(command);
          return new Promise((resolve) => world.held.push({ command, end: () => {
            if (failures[command]) return resolve({ code: 1, out: "", err: `ampify: ${failures[command]}\n` });
            apply[args[0]](args.slice(1));
            return resolve({ code: 0, out: "", err: "" });
          } }));
        }
        if (args[0] === "market" && args[1] === "readme") {
          world.reads.push(command);
          if (world.offline) return Promise.resolve({ code: 1, out: "", err: "cannot reach the catalog" });
          return Promise.resolve({ code: 0, out: readmes[args[2]] || "", err: "" });
        }
        if (args[0] === "market" && args[1] === "seen") {
          world.commands.push(command);
          world.state.new = (world.state.new || []).filter((id) => id !== args[2]);
          return Promise.resolve({ code: 0, out: "", err: "" });
        }
        world.commands.push(command);
        if (failures[command]) return Promise.resolve({ code: 1, out: "", err: `ampify: ${failures[command]}\n` });
        apply[args[0]](args.slice(1));
        return Promise.resolve({ code: 0, out: "", err: "" });
      },
    },
    ReactDOM: { render: (tree, target) => { pages[target.page] = () => tree; } },
    ui: {
      title: { set: () => {} },
      sidebar: { addItem: () => {} },
      // Ampify's settings page is the kernel's: the route is kept, nothing of the app is drawn.
      navigate: (path) => {
        world.routes.push(path);
        if (!pages[path]) return;
        history.push(world.route);
        show(path);
      },
    },
    storage: { get: (key, fallback) => (stored.has(key) ? structuredClone(stored.get(key)) : fallback),
               set: (key, value) => stored.set(key, structuredClone(value)), remove: (key) => stored.delete(key) },
    i18n: fakeI18n(language),  // English unless a test asks for French
    icons: { get: (name) => `<svg data-icon="${name}"/>` },
  };
  const timeouts = new Map();
  let nextTimeout = 1;
  world.runTimeouts = () => {
    const due = [...timeouts.values()];
    timeouts.clear();
    due.forEach((fn) => fn());
  };
  const context = { Ampify: ampify, setTimeout: (fn) => (timeouts.set(nextTimeout, fn), nextTimeout++),
                    clearTimeout: (id) => timeouts.delete(id),
                    setInterval: (fn) => (world.everyFew.set(nextTimeout, fn), nextTimeout++),
                    clearInterval: (id) => world.everyFew.delete(id) };
  runIn(readFileSync(join(examples, "..", "apps", "marketplace", "main.js"), "utf-8"), context);
  pages["/marketplace"] = context.render;
  // The kernel mounts every page of an app when it starts, the one on screen or not.
  if (bothPages) react.mount(() => h("stack", null, pages["/marketplace"](), pages["/marketplace/item"]()));
  else show("/marketplace");
  return { world, page: react.page, back: () => show(history.pop()),            // Opened again from the sidebar: the kernel mounts the page anew.
           open: () => { react.mount(() => null); show("/marketplace"); } };
}

const allNodes = (node) => (typeof node === "object" ? [node, ...node.children.flatMap(allNodes)] : []);
const textsOf = (node) => allNodes(node).filter((child) => child.type === "text").map((child) => child.text);
// A card, or an element of the Marketplace's lists: its picture, its name and its action, what it does.
const isTile = (node) => node.type === "stack" && node.children.length === 3 && node.children[1].type === "row"
  && ["image", "card", "layer"].includes(node.children[0].type);
const cardOf = (page, name) =>
  allNodes(page.tree).find((node) => (node.type === "card" || isTile(node)) && textsOf(node).includes(name));
// A click on the picture of an element opens its page.
const openCard = (page, name) => allNodes(cardOf(page, name)).find((node) => node.onClick).onClick();
const cardTitled = (page, title) => allNodes(page.tree).find((node) => node.type === "card" && node.title === title);
const abilitiesOf = (page) => textsOf(cardTitled(page, "What it can do"));
// By its label, or by its tooltip for a button that only shows an icon (a card's Details).
function buttonIn(node, label) {
  const found = allNodes(node).find((child) => child.type === "button" && (child.label ?? child.tooltip) === label);
  assert.ok(found, `a button "${label}" is shown`);
  return found;
}

const frenchEntry = () => ({
  ...marketEntry("demo", "extension"),
  translations: { fr: { name: "Démo", description: "Un test en français." } },
});

test("the Marketplace shows the French name and description on a French Windows, card and detail view", async () => {
  const { page } = fakeMarketplace({ catalog: [frenchEntry()], language: "fr" });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  const card = cardOf(page, "Démo");
  assert.ok(card, "the card carries the French name");
  assert.ok(textsOf(card).includes("Un test en français"));
  assert.ok(!textsOf(card).includes("Demo"), "the English name is not shown");
  openCard(page, "Démo");
  assert.ok(textsOf(page.tree).includes("Démo"));
  assert.ok(textsOf(page.tree).includes("Un test en français."));
});

test("the Marketplace marks an element new in the catalog until its page is opened", async () => {
  const { world, page, back } = fakeMarketplace({
    catalog: [marketEntry("fresh", "extension"), marketEntry("known", "extension")], fresh: ["fresh"] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.ok(textsOf(cardOf(page, "Fresh")).includes("New"), "the new element carries the mark");
  assert.ok(!textsOf(cardOf(page, "Known")).includes("New"), "an element seen before does not");
  openCard(page, "Fresh");
  await settle();
  assert.ok(world.commands.includes("market seen fresh"), "opening it tells ampify");
  back();
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.ok(!textsOf(cardOf(page, "Fresh")).includes("New"), "the mark is gone once opened");
});

test("the Marketplace does not mark as new what is installed already", async () => {
  const { page } = fakeMarketplace({ catalog: [marketEntry("fresh", "extension")], fresh: ["fresh"],
                                     installed: [marketCopy("fresh", "extension", [], { enabled: true })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.ok(!textsOf(cardOf(page, "Fresh")).includes("New"));
});

test("an element with an update waiting can still be turned off, from its page", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("late", "extension", [], "2.0.0")],
                                            installed: [marketCopy("late", "extension", [], { enabled: true })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Late");
  await settle();
  assert.ok(buttonIn(page.tree, "Update"), "the update keeps the main button");
  buttonIn(page.tree, "Turn off").onClick();
  await settle();
  assert.deepEqual(world.commands, ["extension disable late"]);
});

test("a search finds a name without its accents, and by its English name", async () => {
  const { page } = fakeMarketplace({ language: "fr", catalog: [
    { ...marketEntry("crossfade", "extension"), translations: { fr: { name: "Fondu enchaîné", description: "Mélange deux titres." } } },
    marketEntry("other", "extension")] });
  await settle();
  const search = (text) => {
    allNodes(page.tree).find((node) => node.type === "textfield").onChange({ value: text });
    return textsOf(page.tree).includes("Fondu enchaîné");
  };
  assert.ok(search("enchaine"));
  assert.ok(search("MELANGE"));
  assert.ok(search("crossfade"));
  assert.ok(!search("equalizer"));
});

test("the Marketplace labels a number setting on its slider, like the menu of a choice setting", async () => {
  const settings = [
    { key: "side", label: "Sidebar side", type: "choice", options: ["Right", "Left"], value: "Right" },
    { key: "radius", label: "Panel corners", type: "number", min: 0, max: 24, value: "12" },
  ];
  const installed = [marketCopy("demo", "theme", [], { settings })];
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "theme")], installed });
  await settle();
  buttonIn(page.tree, "Themes").onClick();
  openCard(page, "Demo");
  const panel = cardTitled(page, "Settings");
  const slider = allNodes(panel).find((node) => node.type === "slider");
  assert.equal(slider.label, "Panel corners", "the slider's own header carries the label");
  assert.equal(allNodes(panel).find((node) => node.type === "dropdown").label, "Sidebar side");
  assert.ok(!textsOf(panel).includes("Panel corners"), "no separate caption in the dim secondary text");
});

test("the Marketplace writes a shortcut setting once it reads as keys, or once it is emptied", async () => {
  const settings = [{ key: "skip", label: "Next track", type: "shortcut", value: "Ctrl+Alt+Right", default: "Ctrl+Alt+Right" }];
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], installed: [marketCopy("demo", "extension", [], { settings })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  const type = async (typed) => {
    fieldsOf(page.tree).at(-1).onChange(typed);
    world.runTimeouts();
    await settle();
  };
  await type("ctrl+");
  assert.deepEqual(world.commands, [], "not a shortcut yet");
  assert.equal(fieldsOf(page.tree).at(-1).value, "ctrl+", "what is typed stays");
  await type("ctrl+k");
  assert.deepEqual(world.commands, ["settings extension demo skip Ctrl+K"]);
  fieldsOf(page.tree).at(-1).onChange("ctrl+j");
  await type("ctrl+jk");
  assert.equal(world.commands.length, 1, "nothing is written for keys changed before their turn");
  await type("");
  assert.equal(world.commands.at(-1), "settings extension demo skip ");
});

test("the Marketplace says which setting already has a shortcut, and does not write it twice", async () => {
  const settings = [{ key: "skip", label: "Next track", type: "shortcut", value: "Ctrl+K", default: "Ctrl+K" },
                    { key: "back", label: "Previous track", type: "shortcut", value: "", default: "" }];
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], installed: [marketCopy("demo", "extension", [], { settings })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  fieldsOf(page.tree).at(-1).onChange("ctrl+k");
  world.runTimeouts();
  await settle();
  assert.deepEqual(world.commands, []);
  assert.ok(textsOf(page.tree).includes("Already used: Next track"));
  fieldsOf(page.tree).at(-1).onChange("ctrl+j");
  world.runTimeouts();
  await settle();
  assert.deepEqual(world.commands, ["settings extension demo back Ctrl+J"]);
  assert.ok(!textsOf(page.tree).includes("Already used: Next track"));
});

test("the Marketplace keeps the English text when the element has no translation for the language", async () => {
  const entry = { ...marketEntry("demo", "extension"), translations: { fr: { name: "Démo", description: "Un test." } } };
  const english = fakeMarketplace({ catalog: [entry] });
  await settle();
  buttonIn(english.page.tree, "Extensions").onClick();
  assert.ok(cardOf(english.page, "Demo"), "English Windows keeps the English name");

  const bare = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], language: "fr" });
  await settle();
  buttonIn(bare.page.tree, "Extensions").onClick();
  assert.ok(cardOf(bare.page, "Demo"), "no translation: the English name");
  assert.ok(textsOf(cardOf(bare.page, "Demo")).includes("Test demo"));
});

test("the Marketplace takes the installed copy's translation when the catalog has none", async () => {
  const installed = [marketCopy("demo", "extension", [], { translations: frenchEntry().translations })];
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], installed, language: "fr" });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  const card = cardOf(page, "Démo");
  assert.ok(card, "the card carries the installed copy's French name");
  assert.ok(textsOf(card).includes("Un test en français"));
});

test("Install on a card of an element with permissions opens its detail view, whose Install also turns it on", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension", ["storage"])] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  buttonIn(cardOf(page, "Demo"), "Install…").onClick();
  assert.deepEqual(world.commands, [], "nothing runs before the permissions are shown");
  assert.deepEqual(abilitiesOf(page), ["• keep its settings"], "the detail view lists the permissions");

  buttonIn(page.tree, "Install").onClick();
  await settle();
  assert.deepEqual(world.commands, ["install demo --yes", "extension enable demo"]);
  assert.equal(world.state.installed[0].enabled, true);
  assert.ok(textsOf(page.tree).includes("Demo installed and on"));
  buttonIn(page.tree, "Turn off");
});

test("Install on a card opens the detail view even after that element's page was left", async () => {
  const { world, page, back } = fakeMarketplace({ catalog: [marketEntry("demo", "extension", ["storage"])] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  back();
  await settle();
  buttonIn(cardOf(page, "Demo"), "Install…").onClick();
  assert.deepEqual(world.commands, []);
  assert.deepEqual(abilitiesOf(page), ["• keep its settings"], "the detail view lists the permissions");
});

test("the Marketplace installs and uses a theme without permissions in one click", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")] });
  await settle();
  buttonIn(cardOf(page, "Night"), "Install").onClick();
  await settle();
  assert.deepEqual(world.commands, ["install night --yes", "theme set night"]);
  assert.ok(textsOf(page.tree).includes("Night installed and in use"));
  assert.ok(textsOf(cardOf(page, "Night")).includes("In use"));
});

test("Install puts a theme with permissions in use and turns an app on, from the detail view", async () => {
  const { world, page, back } = fakeMarketplace({
    catalog: [marketEntry("glow", "theme", ["player.read"]), marketEntry("stats", "app", ["library.read"])],
  });
  await settle();
  buttonIn(cardOf(page, "Glow"), "Install…").onClick();
  buttonIn(page.tree, "Install").onClick();
  await settle();
  assert.deepEqual(world.commands, ["install glow --yes", "theme set glow"]);
  assert.equal(world.state.theme, "glow");
  back();
  await settle();

  buttonIn(page.tree, "Apps").onClick();
  buttonIn(cardOf(page, "Stats"), "Install…").onClick();
  buttonIn(page.tree, "Install").onClick();
  await settle();
  assert.deepEqual(world.commands.slice(2), ["install stats --yes", "app enable stats"]);
  assert.ok(textsOf(page.tree).includes("Stats installed and on"));
});

test("a failed install turns nothing on and says ampify's error", async () => {
  const { world, page } = fakeMarketplace({
    catalog: [marketEntry("compact", "snippet")],
    failures: { "install compact --yes": "SHA-256 differs from the catalog's: archive refused" },
  });
  await settle();
  buttonIn(page.tree, "Snippets").onClick();
  buttonIn(cardOf(page, "Compact"), "Install").onClick();
  await settle();
  assert.deepEqual(world.commands, ["install compact --yes"], "no enable after a failed install");
  assert.ok(textsOf(page.tree).includes("ampify: SHA-256 differs from the catalog's: archive refused"));
});

test("examples tagged developer live in the Developers tab, not in the list of their kind", async () => {
  const example = { ...marketEntry("hello", "extension"), tags: ["example", "developer"] };
  const { page } = fakeMarketplace({ catalog: [example, marketEntry("timer", "extension")],
                                     installed: [marketCopy("hello", "extension", [], { tags: ["example", "developer"] })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.ok(cardOf(page, "Timer"));
  assert.ok(!cardOf(page, "Hello"), "the example has left the extensions");

  buttonIn(page.tree, "Developers").onClick();
  assert.ok(cardOf(page, "Hello"));
  assert.ok(!cardOf(page, "Timer"), "only the examples");
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("Examples for people who make extensions")));

  buttonIn(page.tree, "Installed").onClick();
  assert.ok(cardOf(page, "Hello"), "an installed example is still listed with what is installed");
});

test("snippets and extensions are listed in groups, and an extension that only changes the look is with the snippets", async () => {
  const { page } = fakeMarketplace({ catalog: [
    marketEntry("lyrics-style", "snippet"), marketEntry("progress-line", "snippet"),
    marketEntry("hi-res-badge", "extension", ["ui.playbar"]), marketEntry("automix", "extension"),
    marketEntry("unknown", "extension"), { ...marketEntry("tagged", "extension"), tags: ["queue"] }],
    installed: [marketCopy("hi-res-badge", "extension", ["ui.playbar"]), marketCopy("automix", "extension")] });
  const titles = () => allNodes(page.tree).filter((node) => node.variant === "subtitle").map((node) => node.text);
  await settle();
  buttonIn(page.tree, "Snippets").onClick();
  assert.deepEqual(titles(), ["Playback bar", "Lyrics"]);
  assert.ok(cardOf(page, "Hi-res-badge"));
  assertDrawable(page);

  buttonIn(page.tree, "Extensions").onClick();
  assert.deepEqual(titles(), ["Sound and playback", "What plays next", "Other"]);
  assert.ok(!cardOf(page, "Hi-res-badge"));

  buttonIn(page.tree, "Installed").onClick();
  assert.deepEqual(titles(), ["Snippets", "Extensions"]);
});

test("a group of the Marketplace that does not fit starts on the next page instead of being cut", async () => {
  const many = (count, shelf) => Array.from({ length: count }, (_, i) => ({ ...marketEntry(shelf + i, "extension"), tags: [shelf] }));
  const { page } = fakeMarketplace({ catalog: [...many(9, "lyrics"), ...many(18, "sound"), ...many(27, "queue")] });
  const cards = (name) => allNodes(page.tree).filter((node) => node.type === "text" && new RegExp(`^${name}\\d+$`).test(node.text)).length;
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.deepEqual([cards("Lyrics"), cards("Sound")], [9, 0]);
  buttonIn(page.tree, "Next").onClick();
  assert.deepEqual([cards("Lyrics"), cards("Sound"), cards("Queue")], [0, 18, 6], "too long for any page, it fills this one");
  assertDrawable(page);
  buttonIn(page.tree, "Next").onClick();
  assert.equal(cards("Queue"), 21);
});

test("the Developers tab says so when the catalog has no example", async () => {
  const { page } = fakeMarketplace({ catalog: [marketEntry("timer", "extension")] });
  await settle();
  buttonIn(page.tree, "Developers").onClick();
  assert.ok(textsOf(page.tree).includes("No example for developers in the catalog yet."));
});

test("on a card, an action that grants permissions opens the detail view instead of acting", async () => {
  const { world, page, back } = fakeMarketplace({
    catalog: [marketEntry("demo", "extension", ["storage"]), marketEntry("glow", "theme", ["player.read"])],
    installed: [marketCopy("demo", "extension", ["storage"]), marketCopy("glow", "theme", ["player.read"])],
  });
  await settle();
  buttonIn(cardOf(page, "Glow"), "Use…").onClick();
  assert.deepEqual(abilitiesOf(page), ["• see the track that is playing"]);
  back();
  await settle();

  buttonIn(page.tree, "Extensions").onClick();
  buttonIn(cardOf(page, "Demo"), "Turn on…").onClick();
  assert.deepEqual(world.commands, [], "nothing runs before the detail view");
  buttonIn(page.tree, "Turn on").onClick();
  await settle();
  assert.deepEqual(world.commands, ["extension enable demo"]);
});

test("an update that adds a permission to an element that is on is confirmed on the detail view", async () => {
  const { world, page } = fakeMarketplace({
    catalog: [marketEntry("demo", "extension", ["storage", "network:api.example.com"], "1.1.0")],
    installed: [marketCopy("demo", "extension", ["storage"], { enabled: true })],
  });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  buttonIn(cardOf(page, "Demo"), "Update…").onClick();
  assert.deepEqual(world.commands, []);
  assert.deepEqual(abilitiesOf(page),
                   ["• keep its settings", "• send requests to api.example.com (new in version 1.1.0)"]);
  buttonIn(page.tree, "Update").onClick();
  await settle();
  assert.deepEqual(world.commands, ["update demo --yes"]);
  assert.equal(world.state.installed[0].version, "1.1.0");
});

test("a failed uninstall keeps the detail view open with ampify's error", async () => {
  const { world, page } = fakeMarketplace({
    catalog: [marketEntry("demo", "extension")],
    installed: [marketCopy("demo", "extension")],
    failures: { "remove demo --yes": "cannot remove: a file is in use" },
  });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  buttonIn(page.tree, "Uninstall").onClick();
  buttonIn(page.tree, "Confirm uninstall").onClick();
  await settle();
  assert.deepEqual(world.commands, ["remove demo --yes"]);
  assert.ok(textsOf(page.tree).includes("ampify: cannot remove: a file is in use"));
  assert.equal(world.route, "/marketplace/item", "the detail page stays open");
});

test("each tab says in one line what it lists", async () => {
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")] });
  await settle();
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("Everything is free")), "it opens on Discover");
  buttonIn(page.tree, "Themes").onClick();
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("A theme changes how Apple Music looks")));
  buttonIn(page.tree, "Snippets").onClick();
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("A snippet is a small tweak")));
  assert.ok(!textsOf(page.tree).some((text) => text.includes("ampify new")), "no command for someone without a terminal");
  buttonIn(page.tree, "Installed").onClick();
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("What you have installed")));
});

// Where a card sits on the page: which child of the page it is in, so a line added above it shows.
const placeOf = (page, name) => page.tree.children.findIndex((child) => allNodes(child).some(
  (node) => (node.type === "card" || isTile(node)) && textsOf(node).includes(name)));
const depthOf = (node) => (typeof node === "object" ? 1 + Math.max(0, ...node.children.map(depthOf)) : 0);
function assertDrawable(page) {
  assert.ok(depthOf(page.tree) <= 8, `${depthOf(page.tree)} levels, the kernel draws 8 at most`);
  assert.ok(allNodes(page.tree).length <= 400, `${allNodes(page.tree).length} elements, the kernel draws 400 at most`);
  for (const text of textsOf(page.tree)) assert.ok([...text].length <= 500, `a text of ${[...text].length} characters, the kernel draws 500 at most`);
}
// The switch of an element that is installed, on its card.
const flip = (page, name, on) => allNodes(cardOf(page, name)).find((node) => node.type === "toggle").onChange(on);

test("turning a snippet on or off says so without moving the cards under the pointer", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("compact", "snippet")],
                                            installed: [marketCopy("compact", "snippet")], language: "fr" });
  await settle();
  buttonIn(page.tree, "Snippets").onClick();
  const before = placeOf(page, "Compact");
  flip(page, "Compact", true);
  await settle();
  assert.deepEqual(world.commands, ["snippet enable compact"]);
  assert.ok(textsOf(page.tree).includes("Activé : Compact"), "a sentence right for a name of any gender");
  assert.equal(placeOf(page, "Compact"), before, "the card has not moved");
  flip(page, "Compact", false);
  await settle();
  assert.ok(textsOf(page.tree).includes("Désactivé : Compact"));
  assert.equal(placeOf(page, "Compact"), before);
});

test("the catalog's warning after a first snippet turned on takes the status line, not a line above the cards", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("compact", "snippet")],
                                            installed: [marketCopy("compact", "snippet")] });
  await settle();
  buttonIn(page.tree, "Snippets").onClick();
  const before = placeOf(page, "Compact");
  const above = page.tree.children.slice(0, before).map((child) => child.type);
  // The reading after the action finds no catalog: only the installed copy is left to show.
  Object.assign(world.state, { catalogOk: false, catalog: [] });
  world.state.installed[0].description = "Test compact.";
  flip(page, "Compact", true);
  await settle();
  assert.deepEqual(world.commands, ["snippet enable compact"]);
  assert.equal(placeOf(page, "Compact"), before, "the card has not moved");
  assert.deepEqual(page.tree.children.slice(0, before).map((child) => child.type), above, "nothing came above the grid");
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  assert.equal(placeOf(page, "Compact"), before);
  const status = page.tree.children[1];  // under the tabs, the reserved status line
  assert.deepEqual(textsOf(status), ["The catalog cannot be read right now: these are the installed copies."]);
});

test("an action on a detail page leaves its buttons where they were", async () => {
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")],
                                     installed: [marketCopy("demo", "extension")] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  const before = placeOf(page, "Demo");
  buttonIn(page.tree, "Turn on").onClick();
  await settle();
  assert.ok(textsOf(page.tree).includes("Demo turned on"));
  assert.equal(placeOf(page, "Demo"), before, "no line was added above the element");
});

test("an element that cannot load says why on its detail page, not to run ampify doctor", async () => {
  const broken = marketCopy("demo", "extension", [], { valid: false, errors: ["main.js is missing"] });
  const { page } = fakeMarketplace({ installed: [broken] });
  await settle();
  buttonIn(page.tree, "Installed").onClick();
  assert.ok(textsOf(page.tree).includes("Cannot load: open Details to see why"));
  openCard(page, "Demo");
  assert.ok(textsOf(page.tree).includes("• main.js is missing"));
  assert.ok(!textsOf(page.tree).some((text) => text.includes("doctor")));
});

test("an uninstall goes back to the list, which says the element is gone", async () => {
  const { world, page } = fakeMarketplace({ installed: [marketCopy("demo", "extension")] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  buttonIn(page.tree, "Uninstall").onClick();
  buttonIn(page.tree, "Confirm uninstall").onClick();
  await settle();
  await settle();
  assert.equal(world.route, "/marketplace");
  assert.ok(textsOf(page.tree).includes("Demo uninstalled"), "the list keeps what the action said");
  assert.ok(!cardOf(page, "Demo"), "and no longer shows the element");
});

test("the arrow of a detail page goes back to the list as it was left: tab and search", async () => {
  const catalog = ["alpha", "beta", "gamma"].map((id) => marketEntry(id, "extension"));
  const { world, page, back } = fakeMarketplace({ catalog });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  allNodes(page.tree).find((node) => node.type === "textfield").onChange({ value: "beta" });
  openCard(page, "Beta");
  assert.equal(world.route, "/marketplace/item");
  assert.ok(textsOf(page.tree).includes("Test beta."));

  back();
  await settle();
  assert.equal(world.route, "/marketplace");
  assert.equal(allNodes(page.tree).find((node) => node.type === "textfield").value, "beta", "the search is kept");
  assert.ok(cardOf(page, "Beta"), "the Extensions tab is still open");
  assert.ok(!cardOf(page, "Alpha"), "and still filtered");
});

test("a detail page without picture nor description still shows what the element is and does", async () => {
  const bare = { ...marketEntry("plain", "extension"), description: "" };
  const { world, page } = fakeMarketplace({ catalog: [bare], installed: [marketCopy("plain", "extension", [], bare)] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Plain");
  assert.ok(allNodes(page.tree).some((node) => node.type === "icon"), "a tile with the icon of its kind stands in for the picture");
  assert.ok(textsOf(page.tree).includes("No description yet."));
  assert.deepEqual(abilitiesOf(page), ["Asks for no permission."]);
  const about = textsOf(cardTitled(page, "About"));
  assert.ok(about.includes("Made by") && about.includes("Shirowwww"), "the About card says who made it");
  buttonIn(cardTitled(page, "About"), "Open Ampify's settings").onClick();
  assert.deepEqual(world.routes.slice(-1), ["/ampify/settings"]);
});

test("the detail page shows the element's README below the facts, read once", async () => {
  const readme = [
    "# Demo", "", "Shows **what is playing** on the [lock screen](https://example.com).", "",
    "![shot](shot.png)", "", "## How to use it", "", "1. Turn it on.", "2. Play a song,", "   then look.", "",
    "- `Ctrl+L` locks", "", "| Key | What |", "|---|---|", "| a | b |", "", "```", "const x = 1;", "```", "",
  ].join("\n");
  const { world, page, back } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], readmes: { demo: readme } });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  assert.ok(textsOf(page.tree).includes("Reading its description…"), "a line says it is being read");
  await settle();
  const shown = textsOf(cardOf(page, "How to use it"));
  assert.deepEqual(shown, ["Demo", "Shows what is playing on the lock screen.", "How to use it", "1. Turn it on.",
                           "2. Play a song, then look.", "• Ctrl+L locks", "Key  ·  What", "a  ·  b", "const x = 1;"]);
  assert.ok(!textsOf(page.tree).includes("Reading its description…"));

  back();
  await settle();
  openCard(page, "Demo");
  assert.ok(cardOf(page, "How to use it"), "shown at once the second time");
  assert.deepEqual(world.reads, ["market readme demo"]);
});

test("a README that could not be read is read again the next time its page opens", async () => {
  const { world, page, back } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], readmes: { demo: "# Usage" } });
  world.offline = true;
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  await settle();
  assert.ok(!textsOf(page.tree).includes("Usage"));

  world.offline = false;
  back();
  await settle();
  openCard(page, "Demo");
  await settle();
  assert.ok(textsOf(page.tree).includes("Usage"), "shown once the catalog can be reached");
});

test("a long README stays within what the kernel draws, so the detail page and its buttons still show", async () => {
  const readme = Array.from({ length: 400 }, (_, index) => "- line " + index).join("\n");
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], readmes: { demo: readme } });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  await settle();
  assert.ok(textsOf(page.tree).includes("• line 0"));
  assert.ok(allNodes(page.tree).length <= 300, `${allNodes(page.tree).length} elements`);
  buttonIn(page.tree, "Install");
});

test("no text of a detail page goes over the kernel's 500 bytes, and none of its words is lost", async () => {
  const latin = Array.from({ length: 200 }, (_, index) => "word" + index).join(" ");
  const cyrillic = "Длинное описание ".repeat(40).trim();
  const entry = { ...marketEntry("demo", "extension"), description: cyrillic };
  const { page } = fakeMarketplace({ catalog: [entry], readmes: { demo: latin + "\n\n```\n" + "x".repeat(700) + "\n```\n" } });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.ok(textsOf(page.tree).every((text) => Buffer.byteLength(text) <= 500), "the cards fit");
  openCard(page, "Demo");
  await settle();
  const texts = textsOf(page.tree);
  const long = texts.filter((text) => Buffer.byteLength(text) > 500);
  assert.deepEqual(long, [], "every text fits");
  assert.ok(texts.join(" ").includes("word0") && texts.join(" ").includes("word199"));
  assert.equal(texts.filter((text) => text.startsWith("x")).join("").length, 700, "the code is all there");
  assert.equal(texts.filter((text) => text.includes("Длинное")).join(" "), cyrillic);
});

test("a README of long paragraphs also stays within what the kernel draws", async () => {
  const paragraph = Array.from({ length: 250 }, (_, index) => "w" + index).join(" ");
  const readme = Array.from({ length: 90 }, () => paragraph).join("\n\n");
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], readmes: { demo: readme } });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  await settle();
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("w0 w1")));
  assert.ok(allNodes(page.tree).length <= 300, `${allNodes(page.tree).length} elements`);
});

test("a word cut at its only space still leaves every piece within 500 bytes", async () => {
  const readme = "a " + "b".repeat(498) + "中" + "c".repeat(10);
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], readmes: { demo: readme } });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  await settle();
  const pieces = textsOf(page.tree).filter((text) => text.startsWith("b") || text.endsWith("c"));
  assert.ok(pieces.length > 0);
  assert.deepEqual(pieces.filter((text) => Buffer.byteLength(text) > 500), []);
});

test("a detail page without README shows no README card", async () => {
  const { page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  await settle();
  const cards = allNodes(page.tree).filter((node) => node.type === "card");
  assert.deepEqual(cards.map((card) => card.title), [undefined, "What it can do", "About"]);
});

test("a card fills its frame with the preview, at the proportions of the catalog's", async () => {
  const { page } = fakeMarketplace({ catalog: [{ ...marketEntry("night", "theme"), preview: "https://example.com/n.jpg" }] });
  await settle();
  const image = allNodes(cardOf(page, "Night")).find((node) => node.type === "image");
  assert.equal(image.fit, "cover");
  assert.equal(image.ratio, 16 / 9);
});

test("a card says one thing under the name, cut where it reads as a whole", async () => {
  const described = (id, description) => ({ ...marketEntry(id, "snippet"), description });
  const { page } = fakeMarketplace({ catalog: [
    described("colon", "Mixes each song into the next like a DJ: Apple's analysis picks the bar where the next one enters, and the volume follows."),
    described("comma", "Loops a passage of the song playing, like Spicetify's Loopy Loop, and the song goes back to the start each time it ends."),
    described("short", "Hides the buttons nobody uses. Pick them one by one.")] });
  await settle();
  buttonIn(page.tree, "Snippets").onClick();
  assert.ok(textsOf(cardOf(page, "Colon")).includes("Mixes each song into the next like a DJ"));
  assert.ok(textsOf(cardOf(page, "Comma")).includes("Loops a passage of the song playing, like Spicetify's Loopy Loop"));
  assert.ok(textsOf(cardOf(page, "Short")).includes("Hides the buttons nobody uses"));
});

const pictured = (id, kind, extra = {}) => ({ ...marketEntry(id, kind), preview: `https://example.com/${id}.jpg`, ...extra });
// The day, as stats.json writes it, so many days ago on this PC.
const dayBefore = (days) => {
  const day = new Date(Date.now() - days * 24 * 60 * 60 * 1000);
  return [day.getFullYear(), String(day.getMonth() + 1).padStart(2, "0"), String(day.getDate()).padStart(2, "0")].join("-");
};
// The names of the cards of a page, in order.
const cardNames = (page) => allNodes(page.tree).filter(isTile).map((node) => textsOf(node.children[1])[0]);

test("Discover shows three pictures, then every other element in one grid, page by page, examples left out", async () => {
  const covers = Array.from({ length: 30 }, (_, i) => pictured("cover" + i, "snippet", { tags: ["artwork"] }));
  const { world, page } = fakeMarketplace({
    catalog: [...covers, pictured("fullscreen-background", "snippet"), pictured("artist-backdrop", "snippet"),
              pictured("automix", "extension"), pictured("sing", "extension"), pictured("night", "theme"), marketEntry("stats", "app"),
              marketEntry("hello", "extension", [], "1.0.0")].map((entry) => (entry.id === "hello" ? { ...entry, tags: ["developer"] } : entry)),
    installed: [marketCopy("artist-backdrop", "snippet", [], { enabled: true })] });
  await settle();
  const top = () => allNodes(page.tree).filter((node) => node.type === "layer" && node.span).map((node) => textsOf(node)[0]);
  assert.deepEqual(top(), ["Fullscreen-background", "Automix", "Sing"], "what is on already leaves its place");
  assert.equal(allNodes(page.tree).filter((node) => node.type === "grid").length, 2, "the pictures and one grid");
  assert.deepEqual(allNodes(page.tree).filter((node) => node.variant === "subtitle"), [], "no section");
  const first = cardNames(page);
  assert.equal(first.length, 24);
  const visits = world.routes.length;
  buttonIn(page.tree, "Next").onClick();
  assert.deepEqual(world.routes.slice(visits), ["/marketplace"], "asked for again, so drawn from its top");
  assert.deepEqual(top(), []);
  const all = [...first, ...cardNames(page)];
  assert.equal(new Set(all).size, 33);
  assert.equal(all.length, 33, "each once, the pictures not again");
  assert.ok(all.includes("Stats") && !all.includes("Hello"));
});

test("without statistics, Discover puts its first list first, then what is new, with a theme every third card", async () => {
  const { page } = fakeMarketplace({ fresh: ["zebra"], catalog: [
    ...["alpha", "zebra", "copy-link", "queue-flow"].map((id) => marketEntry(id, "extension")),
    ...["amber", "glass", "cosy"].map((id) => marketEntry(id, "theme"))] });
  await settle();
  assert.deepEqual(cardNames(page), ["Queue-flow", "Copy-link", "Glass", "Zebra", "Alpha", "Cosy", "Amber"]);
});

test("with statistics, Discover mixes what is popular, new and just updated", async () => {
  const old = { added: dayBefore(200), updated: dayBefore(100) };
  const { page } = fakeMarketplace({ catalog: [
    { ...marketEntry("copy-link", "extension"), ...old, downloads: 3 },
    { ...marketEntry("alpha", "extension"), ...old, downloads: 90 },
    { ...marketEntry("beta", "extension"), added: dayBefore(200), updated: dayBefore(0), downloads: 90 },
    { ...marketEntry("gamma", "extension"), added: dayBefore(0), updated: dayBefore(0), downloads: 60 },
    { ...marketEntry("popular", "extension"), ...old, downloads: 90000 }] });
  await settle();
  assert.deepEqual(cardNames(page), ["Popular", "Gamma", "Beta", "Alpha", "Copy-link"]);
  assert.ok(textsOf(cardOf(page, "Beta")).includes("Updated"));
  for (const name of ["Alpha", "Gamma", "Popular"]) assert.ok(!textsOf(cardOf(page, name)).includes("Updated"), name);
});

test("the Marketplace reads again when the theme changes elsewhere, and only then", async () => {
  const { world, page } = fakeMarketplace({ theme: "amber", installed: ["amber", "glass"].map((id) => marketCopy(id, "theme")) });
  await settle();
  const tick = async () => { [...world.everyFew.values()].forEach((fn) => fn()); await settle(); };
  const read = world.readings;
  await tick();
  assert.equal(world.readings, read, "the same theme");
  Object.assign(world.state, { theme: "glass" });
  world.kernelTheme = "glass";
  await tick();
  await tick();
  assert.equal(world.readings, read + 1);
  buttonIn(page.tree, "Themes").onClick();
  await settle();
  assert.ok(textsOf(page.tree).some((text) => text.includes("Theme in use: Glass")), textsOf(page.tree).join(" | "));
});

test("a card of Discover keeps its place when its page was opened", async () => {
  const { page, back } = fakeMarketplace({ fresh: ["zebra"], catalog: ["alpha", "zebra"].map((id) => marketEntry(id, "extension")) });
  await settle();
  assert.deepEqual(cardNames(page), ["Zebra", "Alpha"]);
  openCard(page, "Zebra");
  back();
  await settle();
  assert.ok(!textsOf(cardOf(page, "Zebra")).includes("New"));
  assert.deepEqual(cardNames(page), ["Zebra", "Alpha"]);
});

test("a full page of Discover stays under what the kernel draws, every card marked and counted", async () => {
  const catalog = Array.from({ length: 40 }, (_, i) => ({ ...marketEntry("item" + i, i % 3 ? "extension" : "theme"), downloads: 5000 + i }));
  const { page } = fakeMarketplace({ fresh: catalog.map((entry) => entry.id),
    catalog: [...catalog, ...["automix", "sing", "mini-player"].map((id) => pictured(id, "extension"))] });
  await settle();
  assert.ok(allNodes(page.tree).some((node) => node.key === "top"));
  assertDrawable(page);
});

test("the downloads are on the card and the page when known and above zero, short and in the language's way", async () => {
  const counted = (language, downloads) => fakeMarketplace({ language, catalog: [{ ...marketEntry("demo", "extension"), downloads, updated: "2026-12-25" }] });
  const shown = async (language, downloads) => {
    const { page } = counted(language, downloads);
    await settle();
    const card = cardOf(page, "Demo");
    const arrow = allNodes(card).find((node) => node.type === "icon" && node.icon.includes("download"));
    return arrow ? [textsOf(card)[textsOf(card).indexOf("Demo") + 1], arrow.label].map((text) => text.replaceAll("\u00A0", " ")) : null;
  };
  assert.deepEqual(await shown("en", 1), ["1", "1 download"]);
  assert.deepEqual(await shown("en", 999), ["999", "999 downloads"]);
  assert.deepEqual(await shown("en", 1290), ["1.2K", "1.2K downloads"]);
  assert.deepEqual(await shown("en", 999999), ["999K", "999K downloads"]);
  assert.deepEqual(await shown("fr", 1290), ["1,2 k", "1,2 k téléchargements"]);
  assert.deepEqual(await shown("ja", 12900), ["1.2万", "1.2万 ダウンロード"]);
  assert.equal(await shown("en", 0), null);
  assert.equal(await shown("en", undefined), null);

  const { page } = counted("en", 1290);
  await settle();
  openCard(page, "Demo");
  const about = textsOf(cardTitled(page, "About"));
  assert.equal(about[about.indexOf("Downloads") + 1], "1,290");
  assert.equal(about[about.indexOf("Last update") + 1], "Dec 25, 2026");
});

const updatable = (failures = {}) => fakeMarketplace({ failures,
  catalog: [marketEntry("alpha", "extension", [], "1.1.0"), marketEntry("beta", "snippet", [], "1.1.0"),
            marketEntry("gamma", "extension", ["storage"], "1.1.0"), marketEntry("delta", "extension")],
  installed: [marketCopy("alpha", "extension", [], { enabled: true }), marketCopy("beta", "snippet"),
              marketCopy("gamma", "extension"), marketCopy("delta", "extension")] });

test("the Marketplace shows a theme that changed elsewhere while an action was ending", async () => {
  const { world, page } = updatable();
  await settle();
  buttonIn(page.tree, "Installed").onClick();
  world.held = [];
  buttonIn(cardOf(page, "Alpha"), "Update").onClick();
  await settle();
  const held = world.held;
  held.shift().end();
  await settle();
  assert.equal(held.length, 1, "the state is being read, with the theme from before");
  const tick = async () => { [...world.everyFew.values()].forEach((fn) => fn()); await settle(); };
  Object.assign(world.state, { theme: "glass" });
  world.kernelTheme = "glass";
  await tick();
  world.held = null;
  held.shift().end();
  await settle();
  const read = world.readings;
  await tick();
  assert.equal(world.readings, read + 1);
});

test("Update all updates one after the other and leaves out what asks for a new permission", async () => {
  const { world, page } = updatable();
  await settle();
  buttonIn(page.tree, "Installed").onClick();
  assert.ok(textsOf(page.tree).includes("Waiting for you, because the new version asks for a new permission: Gamma 1.1.0"));
  world.held = [];
  buttonIn(page.tree, "Update all").onClick();
  await settle();
  assert.deepEqual(world.commands, ["update alpha --yes"], "one at a time");
  assert.ok(textsOf(page.tree).includes("Updating Alpha (1 of 2)…"));
  assert.ok(buttonIn(page.tree, "Update all").disabled);
  const held = world.held;
  held.shift().end();
  await settle();
  assert.deepEqual(world.commands, ["update alpha --yes", "update beta --yes"]);
  world.held = null;
  held.shift().end();
  await settle();
  assert.ok(textsOf(page.tree).includes("Updated: Alpha 1.1.0, Beta 1.1.0"));
  assert.ok(!allNodes(page.tree).some((node) => node.label === "Update all"), "nothing left to update at once");
  assert.ok(buttonIn(cardOf(page, "Gamma"), "Update"), "its own button stays");
});

test("Update all goes on after a failure and says which one failed", async () => {
  const { world, page } = updatable({ "update beta --yes": "no network" });
  await settle();
  buttonIn(page.tree, "Installed").onClick();
  buttonIn(page.tree, "Update all").onClick();
  await settle();
  assert.deepEqual(world.commands, ["update alpha --yes", "update beta --yes"]);
  assert.ok(textsOf(page.tree).includes("Not updated: Beta (ampify: no network) · Updated: Alpha 1.1.0"));
});

test("the page stays drawable when Update all has many elements, or many failures, to name", async () => {
  const names = Array.from({ length: 30 }, (_, i) => "an-element-with-a-long-name-" + i);
  for (const failures of [{}, Object.fromEntries(names.map((name) => ["update " + name + " --yes", "no network"]))]) {
    const { page } = fakeMarketplace({ failures, catalog: names.map((name) => marketEntry(name, "extension", [], "1.1.0")),
                                       installed: names.map((name) => marketCopy(name, "extension")) });
    await settle();
    buttonIn(page.tree, "Installed").onClick();
    buttonIn(page.tree, "Update all").onClick();
    for (let i = 0; i < names.length; i++) await settle();
    assert.ok(textsOf(page.tree).some((text) => /^(Updated|Not updated): /.test(text)));
    assertDrawable(page);
  }
});

test("the Installed tab says what was updated by itself, day by day", async () => {
  const { world, page } = fakeMarketplace({ installed: ["sing", "cosy", "glass"].map((id) => marketCopy(id, "extension")) });
  const at = (days) => new Date(new Date().setHours(12, 0, 0, 0)).setDate(new Date().getDate() - days);
  world.state.ownUpdates = [{ id: "sing", version: "1.2.3", at: at(1) }, { id: "cosy", version: "1.3.4", at: at(1) },
                            { id: "gone", version: "1.0.0", at: at(1) }, { id: "glass", version: "2.0.0", at: at(3) }];
  await settle();  // the first reading was under way without them
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  assert.ok(!textsOf(page.tree).some((text) => text.startsWith("Ampify updates")), "only on its tab");
  buttonIn(page.tree, "Installed").onClick();
  assert.ok(textsOf(page.tree).includes("Ampify updates everything from the catalog by itself, once a day."));
  const date = new Intl.DateTimeFormat("en", { dateStyle: "medium" }).format(new Date(at(3)));
  assert.equal(textsOf(page.tree).find((text) => text.startsWith("Updated automatically")),
               `Updated automatically yesterday: Sing 1.2.3, Cosy 1.3.4 · ${date}: Glass 2.0.0`);
  assertDrawable(page);
});

test("a search looks in every kind, whatever the tab", async () => {
  const { page } = fakeMarketplace({ catalog: [marketEntry("night", "theme"), marketEntry("nightcore", "extension"), marketEntry("day", "app")] });
  await settle();
  buttonIn(page.tree, "Apps").onClick();
  allNodes(page.tree).find((node) => node.type === "textfield").onChange({ value: "night" });
  assert.ok(cardOf(page, "Night") && cardOf(page, "Nightcore"));
  assert.ok(!cardOf(page, "Day"));
});

test("what is tried can still be taken back after Apple Music starts again", async () => {
  const stored = new Map();
  const first = fakeMarketplace({ catalog: [marketEntry("night", "theme")], stored });
  await settle();
  buttonIn(first.page.tree, "Themes").onClick();
  openCard(first.page, "Night");
  await settle();
  buttonIn(first.page.tree, "Try it").onClick();
  await settle();
  const again = fakeMarketplace({ catalog: [marketEntry("night", "theme")], installed: [marketCopy("night", "theme")], theme: "night", stored });
  await settle();
  assert.ok(textsOf(again.page.tree).includes("You are trying Night."));
  buttonIn(again.page.tree, "Undo").onClick();
  await settle();
  assert.deepEqual(again.world.commands, ["theme clear", "remove night --yes"]);
  assert.equal(stored.size, 0);
});

test("trying an element puts it on, and Undo takes back all of it", async () => {
  const { world, page, back } = fakeMarketplace({
    catalog: [marketEntry("night", "theme"), marketEntry("dawn", "theme"), marketEntry("compact", "snippet")],
    installed: [marketCopy("dawn", "theme"), marketCopy("dusk", "theme")], theme: "dusk" });
  world.state.scheme = "Warm";
  await settle();
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  buttonIn(page.tree, "Themes").onClick();
  openCard(page, "Night");
  buttonIn(page.tree, "Try it").onClick();
  await settle();
  assert.equal(world.state.theme, "night");
  assert.ok(textsOf(page.tree).includes("You are trying Night."));

  // A second theme tried after it: Undo goes back to the one there was before both.
  back();
  await settle();
  assert.ok(textsOf(page.tree).includes("You are trying Night."), "the list says so too");
  openCard(page, "Dawn");
  buttonIn(page.tree, "Try it").onClick();
  await settle();
  world.commands.length = 0;
  buttonIn(page.tree, "Undo").onClick();
  await settle();
  assert.deepEqual(world.commands, ["theme set dusk --scheme Warm", "remove night --yes"]);
  assert.ok(!textsOf(page.tree).some((text) => text.startsWith("You are trying")));

  back();
  await settle();
  buttonIn(page.tree, "Snippets").onClick();
  openCard(page, "Compact");
  buttonIn(page.tree, "Try it").onClick();
  await settle();
  buttonIn(page.tree, "Keep it").onClick();
  assert.ok(!textsOf(page.tree).some((text) => text.startsWith("You are trying")));
  assert.ok(world.state.installed.some((item) => item.id === "compact"), "kept");
});

test("Undo takes back everything tried and not kept, a snippet with the theme tried after it", async () => {
  const { world, page, back } = fakeMarketplace({ catalog: [marketEntry("night", "theme"), marketEntry("compact", "snippet")] });
  const tryIt = async (tab, name) => {
    buttonIn(page.tree, tab).onClick();
    openCard(page, name);
    buttonIn(page.tree, "Try it").onClick();
    await settle();
  };
  await settle();
  await tryIt("Snippets", "Compact");
  back();
  await settle();
  await tryIt("Themes", "Night");
  assert.ok(textsOf(page.tree).includes("You are trying Compact, Night."));
  world.commands.length = 0;
  buttonIn(page.tree, "Undo").onClick();
  await settle();
  assert.deepEqual(world.commands, ["remove compact --yes", "theme clear", "remove night --yes"]);
  assert.deepEqual([world.state.installed.length, world.state.theme], [0, ""]);
});

test("Discover shows its large pictures once the catalog is read, after a first reading without it", async () => {
  const pictured = ["automix", "sing", "mini-player"].map((id) => ({ ...marketEntry(id, "extension"), preview: "https://example.com/" + id + ".jpg" }));
  const { world, page } = fakeMarketplace({ catalog: [] });
  await settle();
  world.state.catalog = pictured;
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  assert.ok(allNodes(page.tree).some((node) => node.key === "top"));
});

test("an element turned off is turned back on from its switch, its permissions seen already", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension", ["storage"])],
                                            installed: [marketCopy("demo", "extension", ["storage"], { enabled: true })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  flip(page, "Demo", false);
  await settle();
  flip(page, "Demo", true);
  await settle();
  assert.deepEqual(world.commands, ["extension disable demo", "extension enable demo"]);
});

test("the Marketplace reads its state once at start, for its list and its detail page", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")], bothPages: true });
  await settle();
  assert.ok(cardOf(page, "Night"), "the list is drawn");
  assert.equal(world.readings, 1);
});

for (const [what, answer] of [["null", "null"], ["an object without its lists", "{}"], ["a list", "[]"],
                              ["half of its catalog", '{"catalogOk":true,"catalog":[{"id":"ni']]) {
  test(`the Marketplace says that the state is unreadable when ampify answers ${what}, then recovers`, async () => {
    const { world, page, open } = fakeMarketplace({ catalog: [marketEntry("night", "theme")], answer });
    await settle();
    assert.deepEqual(textsOf(page.tree), ["Cannot read the state of Ampify: unreadable reply"]);
    world.answer = null;
    open();
    await settle();
    assert.ok(cardOf(page, "Night"));
  });
}

test("the Marketplace keeps the list it has when a later answer is unreadable", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")] });
  await settle();
  world.answer = '{"catalogOk":false}';
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  assert.ok(cardOf(page, "Night"), "the list stays");
  assert.ok(textsOf(page.tree).includes("Cannot read the state of Ampify: unreadable reply"));
});

test("the Marketplace runs an install once when its button is clicked twice", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")] });
  await settle();
  const install = buttonIn(cardOf(page, "Night"), "Install");
  install.onClick();
  install.onClick();  // the second click comes before the button greys
  await settle();
  await settle();
  assert.deepEqual(world.commands, ["install night --yes", "theme set night"]);
});

test("the Marketplace waits for an install started on a detail page before another from the list", async () => {
  const { world, page, back } = fakeMarketplace({ catalog: [marketEntry("dawn", "theme"), marketEntry("night", "theme")] });
  await settle();
  openCard(page, "Dawn");
  await settle();
  world.held = [];
  buttonIn(page.tree, "Install").onClick();
  back();
  await settle();
  assert.equal(buttonIn(cardOf(page, "Night"), "Install").disabled, true, "ampify is at work");
  assert.ok(textsOf(page.tree).includes("Working…"));
  while (world.held.length) {
    world.held.shift().end();
    await settle();
  }
  assert.equal(buttonIn(cardOf(page, "Night"), "Install").disabled, false);
  assert.ok(textsOf(page.tree).includes("Dawn installed and in use"), "the list says how it ended");
});

test("the Marketplace writes two settings changed in a row one after the other", async () => {
  const settings = ["first", "second"].map((key) => ({ key, label: key, type: "toggle", default: false, value: false }));
  const { world, page } = fakeMarketplace({ installed: [marketCopy("demo", "extension", [], { settings })] });
  await settle();
  buttonIn(page.tree, "Installed").onClick();
  buttonIn(cardOf(page, "Demo"), "Settings of Demo").onClick();
  await settle();
  world.held = [];
  const [first, second] = allNodes(page.tree).filter((node) => node.type === "toggle");
  first.onChange(true);
  second.onChange(true);
  await settle();
  assert.deepEqual(world.commands, ["settings extension demo first true"], "both rewrite settings.txt");
  while (world.held.length) {
    world.held.shift().end();
    await settle();
  }
  assert.deepEqual(world.commands, ["settings extension demo first true", "settings extension demo second true"]);
  assert.equal(world.readings, 2, "one reading at start, one after both");
});

test("the Marketplace writes a setting while the catalog is still being read after another", async () => {
  const settings = ["first", "second"].map((key) => ({ key, label: key, type: "toggle", default: false, value: false }));
  const { world, page } = fakeMarketplace({ installed: [marketCopy("demo", "extension", [], { settings })] });
  await settle();
  buttonIn(page.tree, "Installed").onClick();
  buttonIn(cardOf(page, "Demo"), "Settings of Demo").onClick();
  await settle();
  const toggle = (index) => allNodes(page.tree).filter((node) => node.type === "toggle")[index];
  world.held = [];
  toggle(0).onChange(true);
  await settle();
  world.held.shift().end();
  await settle();
  assert.deepEqual(world.held.map((run) => run.command), ["market --json"], "a slow catalog");
  toggle(1).onChange(true);
  await settle();
  assert.deepEqual(world.commands, ["settings extension demo first true", "settings extension demo second true"]);

  for (const run of [world.held.pop(), world.held.shift()]) {
    run.end();
    await settle();
  }
  assert.deepEqual(world.held.map((run) => run.command), ["market --json"], "read again after the last one");
  world.held.shift().end();
  await settle();
  assert.deepEqual([0, 1].map((index) => toggle(index).checked), [true, true]);
});

test("the Marketplace shows the state after an action, not that of a reading started before it", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")] });
  await settle();
  world.held = [];
  buttonIn(page.tree, "Refresh").onClick();
  buttonIn(cardOf(page, "Night"), "Install").onClick();
  await settle();
  const early = world.held.splice(world.held.findIndex((run) => run.command === "market --json"), 1)[0];
  while (world.held.length) {
    world.held.shift().end();
    await settle();
  }
  early.end();
  await settle();
  assert.ok(textsOf(cardOf(page, "Night")).includes("In use"));
  assert.ok(textsOf(page.tree).includes("Night installed and in use"));
});

test("the Marketplace's Settings button opens Ampify's settings page", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")] });
  await settle();
  buttonIn(page.tree, "Open Ampify's settings").onClick();
  assert.deepEqual(world.routes, ["/ampify/settings"]);
});

test("Refresh shows the catalog's warning instead of clearing it", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("night", "theme")] });
  await settle();
  assert.ok(!textsOf(page.tree).includes("Reading the catalog…"), "the first reading leaves no status line behind");
  world.marketError = "ampify: catalog unreachable, cached copy used\n";
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  assert.ok(textsOf(page.tree).includes("ampify: catalog unreachable, cached copy used"));
});

function reactPanel(language) {
  const react = fakeReact();
  const h = react.React.h;
  const host = (type) => (props) => h(type, { ...props, text: type === "text" ? props.children.join("") : undefined }, props.children);
  const components = Object.fromEntries(["Card", "Button", "Toggle", "Slider", "Dropdown", "Tooltip", "Text"]
    .map((name) => [name, host(name.toLowerCase())]));
  const Ampify = {
    React: react.React,
    components,
    ReactDOM: { render: (tree, target) => (assert.equal(target, "panel:react-panel"), react.mount(() => tree)) },
    i18n: fakeI18n(language),
    log: () => {},
    ready: Promise.resolve(),
  };
  runIn(load("react-panel").source, { Ampify, setTimeout, clearTimeout });
  return react.page;
}

test("react-panel counts clicks and opens its timer in the full view", () => {
  const page = reactPanel("en");
  buttonIn(page.tree, "Add one").onClick();
  assert.ok(textsOf(page.tree).includes("Clicks: 1"));
  assert.ok(!allNodes(page.tree).some((node) => node.type === "slider"), "the simple view has no timer");
  allNodes(page.tree).find((node) => node.type === "dropdown").onChange("full");
  const slider = allNodes(page.tree).find((node) => node.type === "slider");
  assert.equal(slider.label, "Length (min)");
  assert.equal(slider.value, 30);
});

test("react-panel speaks French on a French Windows", () => {
  const page = reactPanel("fr");
  assert.ok(textsOf(page.tree).includes("Clics : 0"));
  assert.ok(!textsOf(page.tree).includes("Panneau React"), "the panel's frame shows the name, the view does not");
  buttonIn(page.tree, "Ajouter un").onClick();
  assert.ok(textsOf(page.tree).includes("Clics : 1"));
});

// The UI palette example, with host stand-ins for Grid, Tabs and Menu (their own logic is in the C++ prelude tests).
function uiPalette(language) {
  const react = fakeReact();
  const h = react.React.h;
  const host = (type) => (props) => h(type, { ...props, text: type === "text" ? props.children.join("") : undefined }, props.children);
  const Tabs = (props) => h("tabs", {}, props.options.map((option) =>
    h("tab", { label: option.label, value: option.value, selected: option.value === props.value,
               onClick: () => props.onChange(option.value) })));
  const Menu = (props) => h("menu", { label: props.label }, props.items.map((item) =>
    h("item", { label: item.label, disabled: item.disabled === true, onClick: item.onClick })));
  const components = { Card: host("card"), Button: host("button"), Text: host("text"), Grid: host("grid"), Tabs, Menu,
                       Checkbox: host("checkbox"), ProgressBar: host("progress"), Spinner: host("spinner"),
                       Divider: host("divider") };
  const Ampify = {
    React: react.React,
    components,
    ReactDOM: { render: (tree, target) => (assert.equal(target, "panel:ui-palette"), react.mount(() => tree)) },
    i18n: fakeI18n(language),
    log: () => {},
    ready: Promise.resolve(),
  };
  runIn(load("ui-palette").source, { Ampify, setTimeout, clearTimeout });
  return react.page;
}

test("ui-palette counts a click on each cell of its grid", () => {
  const page = uiPalette("fr");
  assert.ok(buttonIn(page.tree, "Case 1 : 0"), "the grid starts with four cells at zero");
  buttonIn(page.tree, "Case 1 : 0").onClick();
  assert.ok(buttonIn(page.tree, "Case 1 : 1"));
  assert.ok(buttonIn(page.tree, "Case 4 : 0"));
});

test("ui-palette switches to its menu tab and resets the cells from the More flyout", () => {
  const page = uiPalette("en");
  buttonIn(page.tree, "Cell 1: 0").onClick();
  allNodes(page.tree).find((node) => node.type === "tab" && node.label === "Menu").onClick();
  const menu = allNodes(page.tree).find((node) => node.type === "menu");
  assert.equal(menu.label, "More");
  assert.ok(allNodes(page.tree).some((node) => node.type === "item" && node.label === "Not available" && node.disabled));
  allNodes(page.tree).find((node) => node.type === "item" && node.label === "Reset the cells").onClick();
  allNodes(page.tree).find((node) => node.type === "tab" && node.label === "Grid").onClick();
  assert.ok(buttonIn(page.tree, "Cell 1: 0"), "the reset put the count back to zero");
});

test("ui-palette shows a check box, a spinner, progress, a divider and a greyed button on its controls tab", () => {
  const page = uiPalette("en");
  const nodes = () => allNodes(page.tree);
  const tab = (label) => nodes().find((node) => node.type === "tab" && node.label === label);
  buttonIn(page.tree, "Cell 1: 0").onClick();
  tab("Controls").onClick();
  assert.ok(tab("Controls").selected, "the tab that is on is the selected one");
  const busy = nodes().find((node) => node.type === "checkbox" && node.label === "Busy");
  assert.equal(busy.checked, true, "the check box starts checked");
  assert.ok(nodes().some((node) => node.type === "spinner"), "busy: a spinner turns");
  assert.ok(nodes().some((node) => node.type === "progress" && node.value === undefined), "busy: the bar moves by itself");
  assert.ok(nodes().some((node) => node.type === "divider"));
  assert.equal(buttonIn(page.tree, "Reset the cells").disabled, false, "a cell was clicked, so the reset is on");
  busy.onChange(false);
  assert.ok(!nodes().some((node) => node.type === "spinner"));
  const bar = nodes().find((node) => node.type === "progress");
  assert.equal(bar.value, 1, "the bar counts the clicks");
  assert.equal(bar.max, 10);
  buttonIn(page.tree, "Reset the cells").onClick();
  assert.equal(buttonIn(page.tree, "Reset the cells").disabled, true, "nothing to reset: the button is greyed");
});

// A player whose position the test moves, with a clock the test advances: setInterval and setTimeout both run on it.
function fakeGuard({ withSing = true } = {}) {
  const dir = join(examples, "..", "extensions", "playback-guard");  // ships with Ampify, in extensions/
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const world = { now: 0, timers: [], commands: [], logs: [], sing: [],
                  state: { playing: false, positionMs: 0, durationMs: 0, track: null } };
  const command = (name) => (...args) => (need("player.control"), world.commands.push([name, ...args].join(" ")), true);
  const ampify = {
    log: (message) => world.logs.push(String(message)),
    player: {
      state: () => (need("player.read"), structuredClone(world.state)),
      next: command("next"),
      previous: command("previous"),
      seek: command("seek"),
    },
    audio: withSing ? { sing: { onChange: (fn) => (need("audio.sing"), world.sing.push(fn), () => {}) } } : undefined,
  };
  const later = (repeat) => (fn, ms) => world.timers.push({ fn, ms, due: world.now + ms, repeat });
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: ampify, setInterval: later(true), setTimeout: later(false) });
  // Moves time forward one second at a time; a playing song advances unless the test froze it.
  const run = (seconds, { frozen = false } = {}) => {
    for (let i = 0; i < seconds; i++) {
      world.now += 1000;
      if (world.state.playing && !frozen) world.state.positionMs += 1000;
      for (const timer of Array.from(world.timers)) {
        if (timer.due > world.now) continue;
        timer.fn();
        if (timer.repeat) timer.due += timer.ms;
        else world.timers.splice(world.timers.indexOf(timer), 1);
      }
    }
  };
  return { world, run };
}

const rollout = (positionMs = 0) => playing({ ...song("t-rollout", "Rollout", "Artist"), queueItemId: "q1" }, 180_000, positionMs);
const other = () => playing({ ...song("t-other", "Other", "Artist"), queueItemId: "q2" }, 180_000, 0);

test("playback-guard restarts a song frozen while playing, then sends it back where it froze", () => {
  const { world, run } = fakeGuard();
  world.state = rollout();
  run(14);
  assert.deepEqual(world.commands, [], "a song that plays is left alone");

  run(5, { frozen: true });
  assert.deepEqual(world.commands, ["previous"], "past 3 s, previous restarts the same song");
  assert.match(world.logs.join("\n"), /Rollout.*14 s/);

  world.state = rollout(0);  // restarted, from its start
  run(2);
  assert.deepEqual(world.commands, ["previous", "seek 14000"]);
  assert.match(world.logs.join("\n"), /back to 14 s \(sent\)/);
});

test("playback-guard reloads the song through the next one when the restart does not take", () => {
  const { world, run } = fakeGuard();
  world.state = rollout(14_000);
  run(10, { frozen: true });
  assert.deepEqual(world.commands, ["previous", "next"]);

  world.state = { ...other(), playing: true, positionMs: 0 };  // the next song, still loading
  run(1, { frozen: true });
  assert.deepEqual(world.commands, ["previous", "next"], "no previous while the next song loads: Apple ignores it then");
  run(1);
  assert.deepEqual(world.commands, ["previous", "next", "previous"]);
  world.state = { ...rollout(0), track: { ...rollout().track, queueItemId: "q7" } };  // back, with a new queue entry
  run(2);
  assert.deepEqual(world.commands, ["previous", "next", "previous", "seek 14000"]);
});

test("playback-guard sends previous again when Apple ignored it, never past the next song's first seconds", () => {
  const { world, run } = fakeGuard();
  world.state = rollout(14_000);
  run(10, { frozen: true });
  world.state = other();
  run(25);
  assert.deepEqual(world.commands, ["previous", "next", "previous", "previous"]);
  assert.match(world.logs.join("\n"), /did not play again after the reload: Apple did not go back/);
});

test("playback-guard lets a song stand still for 10 s after Sing changes, then watches it again", () => {
  const { world, run } = fakeGuard();
  world.state = rollout(40_000);
  run(2);
  for (const listener of world.sing) listener({ mode: "studio", phase: "buffering" });  // a Dolby Atmos song switches
  run(9, { frozen: true });
  assert.deepEqual(world.commands, [], "Apple's position stands still while the song reloads in stereo");

  run(5, { frozen: true });
  assert.deepEqual(world.commands, ["previous"], "once Sing settled, a song that stays frozen is restarted");
});

test("playback-guard still guards where Sing cannot be followed", () => {
  const { world, run } = fakeGuard({ withSing: false });
  world.state = rollout(20_000);
  run(5, { frozen: true });
  assert.deepEqual(world.commands, ["previous"]);
  assert.match(world.logs.join("\n"), /Sing not followed/);
});

test("playback-guard sends nothing while Apple Music's interface does not answer, then guards again", () => {
  const { world, run } = fakeGuard();
  world.state = { ...rollout(5_000), interfaceStalledMs: 4_000 };  // the window froze: the position stands still
  run(30, { frozen: true });
  assert.deepEqual(world.commands, [], "commands sent to a frozen interface pile up or land on the wrong song");
  assert.equal(world.logs.filter((line) => /interface does not answer/.test(line)).length, 1, "said once per freeze");

  world.state = { ...world.state, interfaceStalledMs: 0 };  // it answers again, the song still stuck
  run(5, { frozen: true });
  assert.deepEqual(world.commands, ["previous"]);
});

test("playback-guard says each freeze, even one that ends while no song is loaded", () => {
  const { world, run } = fakeGuard();
  world.state = { ...rollout(5_000), interfaceStalledMs: 4_000 };
  run(2, { frozen: true });
  world.state = { playing: false, positionMs: 0, durationMs: 0, track: null, interfaceStalledMs: 0 };
  run(2);
  world.state = { ...rollout(5_000), interfaceStalledMs: 4_000 };
  run(2, { frozen: true });
  assert.equal(world.logs.filter((line) => /interface does not answer/.test(line)).length, 2);
});

test("playback-guard holds a repair while the interface does not answer", () => {
  const { world, run } = fakeGuard();
  world.state = rollout(14_000);
  run(4, { frozen: true });
  assert.deepEqual(world.commands, ["previous"]);

  world.state = { ...world.state, interfaceStalledMs: 2_000 };
  run(30, { frozen: true });
  assert.deepEqual(world.commands, ["previous"], "no reload nor give-up meanwhile");
});

test("playback-guard leaves a paused song, a loading song and a song it already repaired twice", () => {
  const { world, run } = fakeGuard();
  world.state = { ...rollout(30_000), playing: false };
  run(20, { frozen: true });
  world.state = rollout(0);  // still loading: position 0
  run(20, { frozen: true });
  assert.deepEqual(world.commands, []);

  world.state = rollout(14_000);
  run(120, { frozen: true });
  assert.equal(world.commands.filter((name) => name === "next").length, 2, "two repairs, then the song is left alone");
});

test("playback-guard leaves alone a song picked while it was restarting a frozen one", () => {
  const { world, run } = fakeGuard();
  world.state = rollout(14_000);
  run(4, { frozen: true });
  assert.deepEqual(world.commands, ["previous"]);

  world.state = other();  // the user clicks another song before the restart time is up
  run(30);
  assert.deepEqual(world.commands, ["previous"], "no reload: it would skip the song just picked");
});

// One stand-in for the player, the playback bar, menus, the sidebar, the panel, http and timers. `used` collects each
// permission the script really asked for, to compare with the manifest.
function featureAmpify(name, { config = {}, storage = new Map(), language = "en", state = null, locale = "en-US" } = {}) {
  const { manifest, source } = load(name);
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const react = fakeReact();
  const h = react.React.h;
  const host = (type) => (props) => h(type, { ...props, text: type === "text" ? props.children.join("") : undefined }, props.children);
  const world = {
    logs: [], commands: [], buttons: [], menus: [], labels: [], sidebar: [], navigated: [], opened: [], gets: [],
    intervals: [], stops: [], handlers: { trackchange: [], statechange: [] }, target: "", inFlight: 0, maxInFlight: 0,
    active: new Map(),
    marks: new Map(),
    finds: [],
    takes: true,  // whether Apple Music takes a song added to the queue
    found: () => null,  // what Ampify.music.find answers
    getAnswer: () => ({ status: 0, text: "" }),
    queue: { available: true, complete: true, items: [] },  // null: queue.list() throws
    state: state ?? { playing: false, positionMs: 0, durationMs: 0, track: null },
  };
  const command = (label) => (...args) => (need("player.control"), world.commands.push([label, ...args].join(" ")), true);
  const Ampify = {
    log: (message) => world.logs.push(String(message)),
    onStop: (fn) => world.stops.push(fn),
    locale,
    config: { get: (key, fallback) => (key in config ? config[key] : fallback) },
    storage: {
      get: (key, fallback) => (need("storage"), storage.has(key) ? structuredClone(storage.get(key)) : fallback),
      set: (key, value) => (need("storage"), storage.set(key, structuredClone(value))),
    },
    player: {
      state: () => (need("player.read"), structuredClone(world.state)),
      on: (event, fn) => (need("player.read"), world.handlers[event].push(fn)),
      next: command("next"),
      play: command("play"),
      seek: command("seek"),
      queue: {
        add: async (id, { position }) => (need("player.control"), world.commands.push(`add ${id} ${position}`), world.takes),
        list: () => {
          need("player.read");
          if (!world.queue) throw new Error("queue unavailable");
          return structuredClone(world.queue);
        },
      },
    },
    uri: {
      build: (kind, id, options = {}) => `https://music.apple.com/${options.storefront || "us"}/${kind}/_/${id}`,
    },
    ui: {
      menu: { addItem: (kind, item) => (need("ui.menu"), world.menus.push({ kind, ...item })) },
      playbar: {
        addButton: (button) => (need("ui.playbar"), world.buttons.push(button), world.buttons.length),
        mark: (id, from, to) => (need("ui.playbar"), world.marks.set(id, [from, to]), true),
      },
      setLabel: (id, label) => (need("ui.playbar"), world.labels.push([id, label])),
      setActive: (id, on) => (need("ui.playbar"), world.active.set(id, on)),
      sidebar: { addItem: (item) => (need("ui.sidebar"), world.sidebar.push(item)) },
      navigate: (path) => (need("ui.page"), world.navigated.push(path)),
    },
    React: react.React,
    components: Object.fromEntries(["Card", "Button", "Toggle", "Dropdown", "Tabs", "Text", "TextField"].map((n) => [n, host(n.toLowerCase())])),
    ReactDOM: { render: (tree, target) => (need("ui." + target.split(":")[0]), (world.target = target), react.mount(() => tree)) },
    icons: { get: (name) => `<svg data-icon="${name}"/>` },
    color: { fromArtwork: async () => ({ VIBRANT: "#F00080" }) },
    music: { find: async (wanted) => (need("player.read"), world.finds.push(wanted), world.found(wanted)) },
    http: {
      get: (url) => {
        need(`network:${new URL(url).host}`);
        world.gets.push(url);
        world.maxInFlight = Math.max(world.maxInFlight, ++world.inFlight);
        return settle().then(() => ({ ...world.getAnswer(url) })).finally(() => world.inFlight--);
      },
      open: (url) => (need(`network:${new URL(url).host}`), world.opened.push(url), true),
    },
    i18n: fakeI18n(language),
  };
  const context = {
    Ampify,
    setInterval: (fn, ms) => world.intervals.push({ fn, ms, cleared: false }) - 1,
    clearInterval: (id) => { if (world.intervals[id]) world.intervals[id].cleared = true; },
    setTimeout: (fn) => setImmediate(fn),
  };
  runIn(source, context);
  const emit = (event, next) => {
    world.state = next;
    for (const fn of world.handlers[event]) fn(structuredClone(next));
  };
  const tick = () => world.intervals.filter((interval) => !interval.cleared).forEach((interval) => interval.fn());
  return { world, context, manifest, used, storage, emit, tick, react };
}

const declared = (manifest) => [...(manifest.permissions ?? [])].sort();

test("skip-list skips a name from the context menu, whatever its case and accents, once per track", () => {
  const fake = featureAmpify("skip-list");
  assert.equal(fake.world.menus[0].kind, "context");
  assert.equal(fake.world.menus[0].label, "Never play this");
  fake.world.menus[0].onClick({ title: "BEYONCÉ" });
  fake.world.menus[0].onClick({ title: "beyonce" });
  assert.deepEqual(fake.storage.get("entries"), [{ name: "BEYONCÉ", artist: "" }], "the same name is listed once");

  fake.emit("trackchange", playing(song("1", "Halo", "Beyoncé"), 200_000));
  fake.emit("statechange", playing(song("1", "Halo", "Beyoncé"), 200_000, 5_000));
  assert.deepEqual(fake.world.commands, ["next"]);
  assert.match(fake.world.logs.at(-1), /skipped "Halo" by Beyoncé/);

  fake.emit("trackchange", playing(song("2", "Halo", "Someone"), 200_000));
  assert.deepEqual(fake.world.commands, ["next"], "another artist plays");
});

test("skip-list matches a whole name, on the title, the artist or the album", () => {
  const entries = [{ name: "Air", artist: "" }, { name: "Greatest Hits", artist: "" }];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", entries]]) });
  fake.emit("trackchange", playing(song("1", "Airbourne", "Airbourne Band", "Other"), 200_000));
  assert.deepEqual(fake.world.commands, [], "Air is not Airbourne");
  fake.emit("trackchange", playing(song("2", "Song", "Someone", "greatest HITS"), 200_000));
  assert.deepEqual(fake.world.commands, ["next"]);
  fake.emit("trackchange", playing(song("3", "Air", "Someone", "Other"), 200_000));
  assert.deepEqual(fake.world.commands, ["next", "next"]);
});

test("skip-list's button lists the playing song with its artist and skips it", () => {
  const fake = featureAmpify("skip-list");
  assert.equal(fake.world.buttons[0].label, "Skip and never play again");
  fake.emit("trackchange", playing(song("1", "Halo", "Beyoncé"), 200_000));
  fake.world.buttons[0].onClick();
  assert.deepEqual(fake.storage.get("entries"), [{ name: "Halo", artist: "Beyoncé" }]);
  assert.deepEqual(fake.world.commands, ["next"], "skipped once, not again by the check");

  fake.emit("trackchange", playing(song("2", "Halo", "Someone"), 200_000));
  assert.deepEqual(fake.world.commands, ["next"], "the same title by another artist plays");
  fake.emit("trackchange", playing(song("3", "halo", "BEYONCE"), 200_000));
  assert.deepEqual(fake.world.commands, ["next", "next"]);
});

test("skip-list leaves live versions, remixes and intros alone until its settings are on", () => {
  const titles = ["Song (Live)", "Song - Live at Wembley", "Song [Live]", "Song (Club Remix)", "Intro", "Interlude", "Funny Skit"];
  const fine = ["Live Forever", "Introduction", "Alive"];
  const off = featureAmpify("skip-list");
  titles.forEach((title, i) => off.emit("trackchange", playing(song(String(i), title, "A"), 100_000)));
  assert.deepEqual(off.world.commands, []);

  const on = featureAmpify("skip-list", { config: { "skip-live": true, "skip-remixes": true, "skip-intros": true } });
  titles.forEach((title, i) => on.emit("trackchange", playing(song("t" + i, title, "A"), 100_000)));
  assert.equal(on.world.commands.length, titles.length);
  fine.forEach((title, i) => on.emit("trackchange", playing(song("f" + i, title, "A"), 100_000)));
  assert.equal(on.world.commands.length, titles.length, "plain titles play");

  const liveOnly = featureAmpify("skip-list", { config: { "skip-live": true } });
  liveOnly.emit("trackchange", playing(song("1", "Song (Club Remix)", "A"), 100_000));
  liveOnly.emit("trackchange", playing(song("2", "Song (Live)", "A"), 100_000));
  assert.deepEqual(liveOnly.world.commands, ["next"], "each setting acts alone");
});

test("skip-list's list opens from Apple Music's menu only, newest first, and removes an entry", () => {
  const entries = [{ name: "Old", artist: "" }, { name: "Halo", artist: "Beyoncé" }];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", entries]]) });
  assert.equal(fake.world.target, "", "nothing opens when Apple Music starts");
  const open = fake.world.menus.find((item) => item.kind === "app");
  assert.equal(open.label, "Skip list");
  open.onClick({});
  assert.equal(fake.world.target, "popup:skip-list");
  assert.deepEqual(textsOf(fake.react.page.tree), ["Halo · Beyoncé", "Old"]);

  fake.world.menus[0].onClick({ title: "New one" });
  assert.equal(textsOf(fake.react.page.tree)[0], "New one", "the list follows the context menu");
  buttonIn(fake.react.page.tree, "Remove").onClick();
  assert.deepEqual(fake.storage.get("entries").map((entry) => entry.name), ["Old", "Halo"]);

  const empty = featureAmpify("skip-list");
  empty.world.menus.find((item) => item.kind === "app").onClick({});
  assert.match(textsOf(empty.react.page.tree)[0], /Nothing is skipped yet/);
});

test("skip-list speaks French on a French Windows and declares exactly the permissions it uses", () => {
  const fake = featureAmpify("skip-list", { language: "fr" });
  assert.equal(fake.world.menus[0].label, "Ne jamais jouer");
  fake.world.menus[0].onClick({ title: "X" });
  fake.emit("trackchange", playing(song("1", "X", "A"), 100_000));
  fake.world.buttons[0].onClick();
  const open = fake.world.menus.find((item) => item.kind === "app");
  assert.equal(open.label, "Liste d'exclusion");
  open.onClick({});
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

const catalogQueue = (title, catalogId) => ({
  available: true, complete: true,
  items: [
    { id: "q0", title: "Earlier", artist: "A", section: "history", catalogId: "1" },
    { id: "q1", title, artist: "A", section: "current", catalogId },
  ],
});
const fieldsOf = (tree) => allNodes(tree).filter((node) => node.type === "textfield");
const openAppMenu = (fake) => fake.world.menus.find((item) => item.kind === "app").onClick({});
const buttonLabels = (tree) => allNodes(tree).filter((node) => node.type === "button").map((node) => node.label);
const pasteAndMerge = (fake, text) => {
  buttonIn(fake.react.page.tree, "Import").onClick();
  fieldsOf(fake.react.page.tree)[0].onChange(text);
  buttonIn(fake.react.page.tree, "Add to the list").onClick();
  return textsOf(fake.react.page.tree);
};

test("skip-list keeps the kind and catalog id of a menu item, and drops what is odd", () => {
  const fake = featureAmpify("skip-list");
  const click = fake.world.menus[0].onClick;
  click({ title: "Halo", item: { kind: "song", id: "123", canonicalId: "x" } });
  click({ title: "Air", item: { kind: "artist", id: "45" } });
  click({ title: "Odd", item: { kind: "bogus", id: "12a" } });
  click({ title: "Local", item: { kind: "song" } });
  click({ title: "Long", item: { kind: "album", id: "1".repeat(20) } });
  click({ title: "Halo", item: { kind: "song", id: "123" } });
  assert.deepEqual(fake.storage.get("entries"), [
    { name: "Halo", artist: "", kind: "song", id: "123" },
    { name: "Air", artist: "", kind: "artist", id: "45" },
    { name: "Odd", artist: "" },
    { name: "Local", artist: "", kind: "song" },
    { name: "Long", artist: "", kind: "album" },
  ]);
});

test("skip-list matches an album entry on the album only and an artist entry on the artist only", () => {
  const entries = [{ name: "Greatest Hits", artist: "", kind: "album" }, { name: "Air", artist: "", kind: "artist" }];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", entries]]) });
  fake.emit("trackchange", playing(song("1", "Greatest Hits", "Someone", "Other"), 100_000));
  fake.emit("trackchange", playing(song("2", "Air", "Someone", "Air"), 100_000));
  assert.deepEqual(fake.world.commands, [], "a song or an album of that name is not the artist or the album");
  fake.emit("trackchange", playing(song("3", "Song", "Someone", "greatest HITS"), 100_000));
  fake.emit("trackchange", playing(song("4", "Song", "AIR", "Other"), 100_000));
  assert.deepEqual(fake.world.commands, ["next", "next"]);
});

test("skip-list matches a song entry on its catalog id, else on its name", () => {
  const entries = [{ name: "Old Title", artist: "", kind: "song", id: "123" }, { name: "Halo", artist: "Beyoncé", kind: "song" }];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", entries]]) });
  fake.world.queue = catalogQueue("Renamed", "123");
  fake.emit("trackchange", playing(song("1", "Renamed", "Someone"), 100_000));
  assert.deepEqual(fake.world.commands, ["next"], "the catalog id of the current queue item matches");

  fake.world.queue = catalogQueue("Other", "999");
  fake.emit("trackchange", playing(song("2", "Other", "Someone"), 100_000));
  fake.world.queue = catalogQueue("Elsewhere", "123");
  fake.emit("trackchange", playing(song("3", "Not that one", "Someone"), 100_000));
  assert.deepEqual(fake.world.commands, ["next"], "another id, or a queue item that is not the playing song, does not match");

  fake.emit("trackchange", playing(song("4", "halo", "BEYONCE", "Air"), 100_000));
  fake.emit("trackchange", playing(song("5", "Halo", "Someone"), 100_000));
  fake.emit("trackchange", playing(song("6", "Song", "Halo", "Halo"), 100_000));
  assert.deepEqual(fake.world.commands, ["next", "next"], "the name falls back on the title and the artist, not on an album");
});

test("skip-list falls back on the name when the queue is missing, unavailable or throws", () => {
  const entry = { name: "Halo", artist: "", kind: "song", id: "123" };
  for (const queue of [null, { available: false, items: [] }, {}, { items: [null, { section: "current" }] }]) {
    const fake = featureAmpify("skip-list", { storage: new Map([["entries", [entry]]]) });
    fake.world.queue = queue;
    fake.emit("trackchange", playing(song("1", "Halo", "Someone"), 100_000));
    fake.emit("trackchange", playing(song("2", "Other", "Someone"), 100_000));
    assert.deepEqual(fake.world.commands, ["next"], JSON.stringify(queue));
  }
});

test("skip-list does not match a song entry with a known id on a same-titled song with another id", () => {
  const entries = [{ name: "Halo", artist: "", kind: "song", id: "123" }];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", entries]]) });
  fake.world.queue = catalogQueue("Halo", "999");
  fake.emit("trackchange", playing(song("1", "Halo", "Someone"), 100_000));
  assert.deepEqual(fake.world.commands, [], "another catalog id is another song");
  fake.world.queue = catalogQueue("Halo", "123");
  fake.emit("trackchange", playing(song("2", "Halo", "Someone"), 100_000));
  assert.deepEqual(fake.world.commands, ["next"]);
});

test("skip-list matches a kind it cannot read from a track on nothing, and a legacy entry on any name", () => {
  const kinds = ["playlist", "composer", "genre", "station", "video", "concert", "container"];
  const entries = kinds.map((kind) => ({ name: "Match", artist: "", kind }));
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", entries]]) });
  fake.emit("trackchange", playing(song("1", "Match", "Match", "Match"), 100_000));
  assert.deepEqual(fake.world.commands, [], "a title, artist or album of that name is not a playlist or a genre");

  const legacy = featureAmpify("skip-list", { storage: new Map([["entries", [{ name: "Match", artist: "" }]]]) });
  legacy.emit("trackchange", playing(song("2", "Song", "Someone", "match"), 100_000));
  assert.deepEqual(legacy.world.commands, ["next"]);
});

test("skip-list cuts an export by UTF-8 bytes, so Japanese, Chinese and Russian names fit a text field", () => {
  const long = (char) => char.repeat(190);
  const list = [
    ...Array.from({ length: 12 }, (_, i) => ({ name: "日本語の曲名" + i, artist: "アーティスト" + i })),
    { name: long("中"), artist: long("Я") },
    { name: "Ж".repeat(60), artist: "😀".repeat(60) },
  ];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", list]]) });
  openAppMenu(fake);
  buttonIn(fake.react.page.tree, "Export").onClick();
  const parts = [];
  for (;;) {
    const [field] = fieldsOf(fake.react.page.tree);
    assert.ok(Buffer.byteLength(field.value, "utf8") <= 500, "a text holds 500 bytes at most");
    parts.push(field.value);
    const next = allNodes(fake.react.page.tree).find((node) => node.type === "button" && node.label === "Next");
    if (!next) break;
    next.onClick();
  }
  const exported = parts.flatMap((part) => JSON.parse(part));
  assert.equal(exported.length, list.length);
  assert.deepEqual(exported.slice(0, 12), list.slice(0, 12));
  assert.ok(Buffer.byteLength(exported[12].name, "utf8") <= 80, "a long name is cut by bytes");
  assert.ok(exported[12].name.length > 0 && exported[13].artist.length > 0);
  assert.ok(!exported.some((entry) => /�|[\ud800-\udbff](?![\udc00-\udfff])/.test(entry.name + entry.artist)), "no character cut in half");
});

test("skip-list exports its list as compact JSON, in parts a text field can hold", () => {
  const list = Array.from({ length: 40 }, (_, i) => ({ name: "Song " + i + "x".repeat(20), artist: "Artist " + i }));
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", list]]) });
  openAppMenu(fake);
  buttonIn(fake.react.page.tree, "Export").onClick();
  const parts = [];
  for (;;) {
    const [field] = fieldsOf(fake.react.page.tree);
    assert.ok(field.value.length <= 500, "a text holds 500 characters at most");
    parts.push(field.value);
    const next = allNodes(fake.react.page.tree).find((node) => node.type === "button" && node.label === "Next");
    if (!next) break;
    assert.match(textsOf(fake.react.page.tree).join("|"), new RegExp(`Part ${parts.length} of \\d+`));
    next.onClick();
  }
  assert.ok(parts.length > 1);
  assert.deepEqual(parts.flatMap((part) => JSON.parse(part)), list);
  assert.ok(parts.every((part) => !part.includes("\n") && !part.includes(": ")), "compact");

  const empty = featureAmpify("skip-list", { storage: new Map([["entries", list.slice(0, 2)]]) });
  openAppMenu(empty);
  buttonIn(empty.react.page.tree, "Export").onClick();
  assert.equal(fieldsOf(empty.react.page.tree)[0].value, JSON.stringify(list.slice(0, 2)));
  assert.ok(!buttonLabels(empty.react.page.tree).includes("Next"), "one part has no Next");
  buttonIn(empty.react.page.tree, "Done").onClick();
  assert.equal(fieldsOf(empty.react.page.tree).length, 0);
});

test("skip-list imports what it exported, part by part", () => {
  const list = [
    { name: "Halo", artist: "Beyoncé", kind: "song", id: "123" }, { name: "Air", artist: "", kind: "artist" },
    { name: "Greatest Hits", artist: "" }, { name: "He said \"no\"", artist: "A\\B" },
  ];
  const source = featureAmpify("skip-list", { storage: new Map([["entries", list]]) });
  openAppMenu(source);
  buttonIn(source.react.page.tree, "Export").onClick();
  const exported = fieldsOf(source.react.page.tree)[0].value;

  const target = featureAmpify("skip-list");
  openAppMenu(target);
  assert.ok(pasteAndMerge(target, exported).includes("Added 4, skipped 0."));
  assert.deepEqual(target.storage.get("entries"), list);
  assert.ok(pasteAndMerge(target, exported).includes("Added 0, skipped 4."), "a second import adds nothing");
  assert.deepEqual(target.storage.get("entries"), list);
});

test("skip-list's import validates strictly, drops unknown fields and skips duplicates", () => {
  const known = [{ name: "Known", artist: "" }];
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", known]]) });
  openAppMenu(fake);
  const long = "n".repeat(300);
  const texts = pasteAndMerge(fake, JSON.stringify([
    { name: "Halo", artist: "Beyoncé", kind: "song", id: "123", extra: "x", count: 5 },
    { name: "halo", artist: "BEYONCÉ", kind: "song", id: "123" },
    { name: "KNOWN" },
    { name: "" }, { name: "  " }, { name: 5 }, "text", null, [1], { artist: "No name" },
    { name: "Air", kind: "nope", id: "x1" },
    { name: "Album", artist: 7 },
    { name: long },
  ]));
  assert.ok(texts.includes("Added 3, skipped 10."), texts.join("|"));
  assert.deepEqual(fake.storage.get("entries"), [
    ...known,
    { name: "Halo", artist: "Beyoncé", kind: "song", id: "123" },
    { name: "Air", artist: "" },
    { name: "n".repeat(200), artist: "" },
  ]);
});

test("skip-list's import reports invalid text and never throws", () => {
  const fake = featureAmpify("skip-list");
  openAppMenu(fake);
  for (const [text, message] of [
    ["", "This is not valid JSON."], ["{nope", "This is not valid JSON."], ["[{\"name\":\"A\"}", "This is not valid JSON."],
    ["{\"name\":\"A\"}", "The text must be a JSON list of entries."], ["\"text\"", "The text must be a JSON list of entries."],
    ["null", "The text must be a JSON list of entries."], ["x".repeat(200_001), "This text is too long to import."],
  ]) {
    assert.ok(pasteAndMerge(fake, text).includes(message), `${text.slice(0, 20)}: ${message}`);
  }
  assert.equal(fake.storage.get("entries"), undefined, "nothing was stored");
});

test("skip-list's import stops at 500 entries and keeps the ones it has", () => {
  const known = Array.from({ length: 499 }, (_, i) => ({ name: "Known " + i, artist: "" }));
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", known]]) });
  openAppMenu(fake);
  const texts = pasteAndMerge(fake, JSON.stringify([{ name: "New 1" }, { name: "New 2" }, { name: "New 3" }]));
  assert.ok(texts.includes("Added 1, skipped 2."), texts.join("|"));
  const entries = fake.storage.get("entries");
  assert.equal(entries.length, 500);
  assert.deepEqual(entries.slice(0, 499), known);
  assert.equal(entries[499].name, "New 1");
});

test("skip-list's import reads each name a few times only, so that a full list fits in one click", (context) => {
  const fake = featureAmpify("skip-list");
  openAppMenu(fake);
  const list = Array.from({ length: 500 }, (_, i) => ({ name: "Song " + i, artist: "Artist " + (i % 60) }));
  // The extension runs in a context of its own, with its own String: reached through one of its functions.
  const itsString = buttonIn(fake.react.page.tree, "Import").onClick.constructor("return String.prototype")();
  const normalize = context.mock.method(itsString, "normalize");

  assert.ok(pasteAndMerge(fake, JSON.stringify(list)).includes("Added 500, skipped 0."));

  assert.ok(normalize.mock.callCount() > 0, "counted");
  assert.ok(normalize.mock.callCount() < 500 * 10, `${normalize.mock.callCount()} readings`);
});

test("skip-list's panel stays under the interface's 300 nodes with a full list, in every view", () => {
  const full = Array.from({ length: 500 }, (_, i) => ({ name: "Entry " + i, artist: "Artist", kind: "song", id: String(i + 1) }));
  const fake = featureAmpify("skip-list", { storage: new Map([["entries", full]]) });
  openAppMenu(fake);
  assert.ok(allNodes(fake.react.page.tree).length <= 300, "list");
  buttonIn(fake.react.page.tree, "Export").onClick();
  assert.ok(allNodes(fake.react.page.tree).length <= 300, "export");
  buttonIn(fake.react.page.tree, "Done").onClick();
  buttonIn(fake.react.page.tree, "Import").onClick();
  assert.ok(allNodes(fake.react.page.tree).length <= 300, "import");
  for (const text of textsOf(fake.react.page.tree)) assert.ok(text.length <= 500);
});

const withoutDate = (list) => list.map(({ added, ...rest }) => (assert.equal(typeof added, "number"), rest));
const rowWith = (tree, text) =>
  allNodes(tree).find((node) => node.type === "row" && textsOf(node).some((shown) => shown.startsWith(text)));
const bookmarked = (list, options = {}) => featureAmpify("bookmarks", { storage: new Map([["bookmarks", list]]), ...options });

const lineOf = (fake, title) => allNodes(fake.react.page.tree).find((node) => node.type === "card" && textsOf(node)[0] === title);
const removeOn = (line) => allNodes(line).find((node) => node.type === "button");

test("bookmarks keeps the cover of what it shows, of that very item only", async () => {
  const list = [
    { title: "Currents", kind: "album", id: "77", added: 1 }, { title: "Twin", kind: "album", id: "78", added: 2 },
    { title: "Mix", kind: "playlist", id: "pl.x", added: 3 }, { title: "Halo", artist: "Beyoncé", positionMs: 5_000, added: 4 },
  ];
  const fake = bookmarked(list);
  fake.world.found = ({ name }) => ({ id: name === "Halo" ? "9" : "77", artwork: "https://x.mzstatic.com/" + name + ".jpg" });
  openAppMenu(fake);
  await flush();
  assert.deepEqual(fake.world.finds.map(({ name }) => name), ["Halo", "Twin", "Currents"], "a playlist has none by its name");
  assert.deepEqual(fake.storage.get("bookmarks").map(({ cover }) => cover), ["https://x.mzstatic.com/Currents.jpg", undefined, undefined, "https://x.mzstatic.com/Halo.jpg"]);
});

test("bookmarks looks again for a cover it asked for without a network", async () => {
  const fake = bookmarked([{ title: "Currents", kind: "album", id: "77", added: 1 }]);
  fake.world.found = () => { throw new Error("no network"); };
  openAppMenu(fake);
  await flush();
  assert.equal(fake.storage.get("bookmarks")[0].cover, undefined);
  fake.world.found = () => ({ id: "77", artwork: "https://x.mzstatic.com/c.jpg" });
  await fake.context.findCovers(fake.storage.get("bookmarks"));  // the list opened again
  assert.equal(fake.storage.get("bookmarks")[0].cover, "https://x.mzstatic.com/c.jpg");
});

test("bookmarks opens a moment of one's own file only once a song is loaded", () => {
  const fake = bookmarked([{ title: "Demo", artist: "Me", positionMs: 5_000, libraryId: "CE79C44B65F9D11F", added: 1 }]);
  openAppMenu(fake);
  assert.equal(lineOf(fake, "Demo").onClick, undefined, "nothing to play it after, and no page to open");
  fake.emit("trackchange", playing(song("1", "Halo", "Beyoncé"), 200_000, 83_000));
  assert.equal(typeof lineOf(fake, "Demo").onClick, "function");
});

test("bookmarks' button lights up for a moment once the song is kept, and every page of the list opens", async () => {
  const fake = bookmarked(Array.from({ length: 70 }, (_, i) => ({ title: "Old " + i, added: i })));
  const [button] = fake.world.buttons;
  button.onClick();
  assert.equal(fake.world.active.size, 0, "nothing plays");
  fake.emit("statechange", playing(song("1", "Halo", "Beyoncé"), 200_000, 83_000));
  button.onClick();
  assert.equal(fake.world.active.get(1), true);
  await flush();
  assert.equal(fake.world.active.get(1), false);
  openAppMenu(fake);
  assert.ok(textsOf(fake.react.page.tree).includes("1–30 of 71"));
  buttonIn(fake.react.page.tree, "Older").onClick();
  buttonIn(fake.react.page.tree, "Older").onClick();
  assert.ok(textsOf(fake.react.page.tree).includes("61–71 of 71") && lineOf(fake, "Old 0"));
});

test("bookmarks stores a menu item with its kind and id, only the ones Apple gives", () => {
  const fake = featureAmpify("bookmarks");
  assert.equal(fake.world.menus[0].kind, "context");
  assert.equal(fake.world.menus[0].label, "Bookmark");
  const click = fake.world.menus[0].onClick;
  click({ title: "Halo", item: { kind: "song", id: "123", canonicalId: "x" } });
  click({ title: "Halo", item: { kind: "song", id: "123" } });
  click({ title: "Chill", item: { kind: "playlist", id: "pl.u-abc" } });
  click({ title: "Local song" });
  click({ title: "Odd", item: { kind: "bogus", id: "../x" } });
  click({ title: "" });
  assert.deepEqual(withoutDate(fake.storage.get("bookmarks")), [
    { title: "Halo", kind: "song", id: "123" }, { title: "Chill", kind: "playlist", id: "pl.u-abc" },
    { title: "Local song" }, { title: "Odd" },
  ]);
});

test("bookmarks' button saves the playing song with its position and catalog id when known", () => {
  const fake = featureAmpify("bookmarks");
  assert.equal(fake.world.buttons[0].label, "Bookmark this moment");
  assert.equal(fake.world.buttons[0].icon, "");
  fake.world.buttons[0].onClick();
  assert.equal(fake.storage.get("bookmarks"), undefined, "nothing plays");

  fake.emit("statechange", playing(song("1", "Halo", "Beyoncé"), 200_000, 83_000));
  fake.world.queue = catalogQueue("Halo", "555");
  fake.world.buttons[0].onClick();
  fake.world.queue = null;
  fake.emit("statechange", playing(song("1", "Halo", "Beyoncé"), 200_000, 90_000));
  fake.world.buttons[0].onClick();
  assert.deepEqual(withoutDate(fake.storage.get("bookmarks")), [
    { title: "Halo", artist: "Beyoncé", positionMs: 83_000, catalogId: "555" },
    { title: "Halo", artist: "Beyoncé", positionMs: 90_000 },
  ]);
});

test("a long name is cut between two characters, not in the middle of an emoji", () => {
  const long = "a".repeat(199) + "\u{1F3B5}\u{1F3B5}";
  const kept = "a".repeat(199) + "\u{1F3B5}";
  const marks = featureAmpify("bookmarks");
  marks.world.menus[0].onClick({ title: long });
  assert.equal(marks.storage.get("bookmarks")[0].title, kept);
  const skips = featureAmpify("skip-list");
  skips.world.menus[0].onClick({ title: long, item: { kind: "album", id: "7" } });
  assert.equal(skips.storage.get("entries")[0].name, kept);
  const history = historyAmpify();
  history.world.state = { playing: true, positionMs: 0, track: { id: "t-1", queueItemId: 1, title: long, artist: long, album: long } };
  history.tick(4);
  const [{ title, artist, album }] = history.stored.get("entries");
  assert.deepEqual([title, artist, album], [kept, kept, kept]);
});

test("bookmarks keeps 200 at most and cuts long titles", () => {
  const old = Array.from({ length: 200 }, (_, i) => ({ title: "Old " + i, added: i }));
  const fake = bookmarked(old);
  fake.world.menus[0].onClick({ title: "t".repeat(300) });
  const stored = fake.storage.get("bookmarks");
  assert.equal(stored.length, 200);
  assert.equal(stored[0].title, "Old 1", "the oldest goes");
  assert.equal(stored.at(-1).title.length, 200);
});

test("bookmarks' list opens from Apple Music's menu only, newest first, with moments as m:ss", () => {
  const list = [
    { title: "Old", kind: "album", id: "1", added: 1 },
    { title: "Halo", artist: "Beyoncé", positionMs: 83_000, added: 2 },
    { title: "Long", artist: "A", positionMs: 3_725_000, added: 3 },
  ];
  const fake = bookmarked(list);
  assert.equal(fake.world.target, "");
  const open = fake.world.menus.find((item) => item.kind === "app");
  assert.equal(open.label, "Bookmarks");
  open.onClick({});
  assert.equal(fake.world.target, "popup:bookmarks");
  assert.deepEqual(textsOf(fake.react.page.tree), ["Long", "A", "62:05", "Halo", "Beyoncé", "1:23", "Old", "Album"]);
  fake.world.menus[0].onClick({ title: "New", item: { kind: "artist", id: "9" } });
  assert.equal(textsOf(fake.react.page.tree)[0], "New", "the list follows the menu");

  const empty = featureAmpify("bookmarks");
  empty.world.menus.find((item) => item.kind === "app").onClick({});
  assert.match(textsOf(empty.react.page.tree)[0], /Nothing is bookmarked yet/);
});

test("bookmarks opens an item in Apple Music with the link built from its kind and id", () => {
  const list = [{ title: "Chill", kind: "playlist", id: "pl.u-abc", added: 1 }, { title: "Album", kind: "album", id: "77", added: 2 }];
  const fake = bookmarked(list, { locale: "fr-FR" });
  openAppMenu(fake);
  lineOf(fake, "Album").onClick();
  lineOf(fake, "Chill").onClick();
  assert.deepEqual(fake.world.opened, ["https://music.apple.com/fr/album/_/77", "https://music.apple.com/fr/playlist/_/pl.u-abc"]);
  const plain = bookmarked(list);
  openAppMenu(plain);
  lineOf(plain, "Album").onClick();
  assert.equal(plain.world.opened[0], "https://music.apple.com/us/album/_/77");
});

test("bookmarks seeks inside the song playing, else plays the song from that moment", async () => {
  const moment = { title: "Halo", artist: "Beyoncé", positionMs: 83_000, catalogId: "555", added: 1 };
  const fake = bookmarked([moment]);
  openAppMenu(fake);
  fake.emit("trackchange", playing(song("9", "Other", "Someone"), 100_000));
  lineOf(fake, "Halo").onClick();
  await settle();
  assert.deepEqual(fake.world.commands, ["add 555 next", "next"]);
  fake.emit("trackchange", playing(song("8", "Between", "Someone"), 100_000));
  assert.equal(fake.world.commands.length, 2, "not its song yet");
  fake.emit("trackchange", { ...playing(song("1", "Halo", "Beyoncé"), 200_000), playing: false });
  assert.deepEqual(fake.world.commands.slice(2), ["seek 83000", "play"]);
  assert.deepEqual(fake.world.opened, []);

  fake.world.queue = catalogQueue("Halo", "555");
  fake.emit("trackchange", playing(song("1", "Halo", "Beyoncé feat. Someone"), 200_000));
  assert.equal(fake.world.commands.length, 4, "a moment is gone to once");
  lineOf(fake, "Halo").onClick();
  assert.deepEqual(fake.world.commands.slice(4), ["seek 83000"], "same catalog id");

  const named = bookmarked([{ title: "Halo", artist: "Beyoncé", positionMs: 5_000, added: 1 }]);
  openAppMenu(named);
  named.emit("trackchange", playing(song("1", "HALO", "beyonce"), 200_000));
  lineOf(named, "Halo").onClick();
  assert.deepEqual(named.world.commands, ["seek 5000"], "same name and artist when no id is known");
  named.emit("trackchange", playing(song("2", "Else", "Someone"), 200_000));
  assert.equal(lineOf(named, "Halo").onClick, undefined, "no id and not playing: nothing to open");
});

test("bookmarks opens the song's page when Apple Music does not take it, and goes to the moment once it plays", async () => {
  const fake = bookmarked([{ title: "Halo", artist: "Beyoncé", positionMs: 83_000, catalogId: "555", added: 1 }]);
  fake.world.takes = false;
  openAppMenu(fake);
  fake.emit("trackchange", playing(song("9", "Other", "Someone"), 100_000));
  lineOf(fake, "Halo").onClick();
  await settle();
  assert.deepEqual(fake.world.opened, ["https://music.apple.com/us/song/_/555"]);
  fake.emit("trackchange", playing(song("1", "Halo", "Beyoncé"), 200_000));
  assert.deepEqual(fake.world.commands, ["add 555 next", "seek 83000"]);
});

test("bookmarks' list has a sidebar entry, unless switched off, and a search once it is long", () => {
  const list = Array.from({ length: 9 }, (_, i) => ({ title: "Song " + i, artist: i === 4 ? "Beyoncé" : "Other", positionMs: 0, added: i }));
  const fake = bookmarked(list);
  fake.world.sidebar[0].onClick();
  allNodes(fake.react.page.tree).find((node) => node.type === "textfield").onChange("beyonce");
  const lines = () => allNodes(fake.react.page.tree).filter((node) => node.type === "card").map((node) => textsOf(node)[0]);
  assert.deepEqual(lines(), ["Song 4"]);
  removeOn(lineOf(fake, "Song 4")).onClick();
  assert.ok(!fake.storage.get("bookmarks").some(({ title }) => title === "Song 4"), "the one shown, not the first of the list");
  assert.equal(bookmarked(list, { config: { sidebar: false } }).world.sidebar.length, 0);
});

test("bookmarks removes an entry, and puts it back where it was", () => {
  const fake = bookmarked([{ title: "A", added: 1 }, { title: "B", added: 2 }]);
  openAppMenu(fake);
  removeOn(lineOf(fake, "B")).onClick();
  assert.deepEqual(withoutDate(fake.storage.get("bookmarks")), [{ title: "A" }]);
  assert.deepEqual(textsOf(fake.react.page.tree), ["Removed: B", "A"]);

  buttonIn(fake.react.page.tree, "Undo").onClick();
  assert.deepEqual(withoutDate(fake.storage.get("bookmarks")), [{ title: "A" }, { title: "B" }]);
  assert.deepEqual(textsOf(fake.react.page.tree), ["B", "A"]);
});

test("bookmarks' panel stays under 300 nodes, speaks French, and declares exactly the permissions it uses", () => {
  const full = Array.from({ length: 200 }, (_, i) => ({ title: "Song " + i, kind: "song", id: String(i + 1), added: i }));
  const big = bookmarked(full);
  openAppMenu(big);
  assert.ok(allNodes(big.react.page.tree).length <= 300);

  const fake = bookmarked([{ title: "Halo", kind: "song", id: "1", added: 1 }], { language: "fr" });
  assert.equal(fake.world.menus[0].label, "Ajouter un signet");
  fake.world.queue = catalogQueue("Halo", "1");
  fake.emit("statechange", playing(song("1", "Halo", "A"), 100_000, 1_000));
  fake.world.buttons[0].onClick();
  openAppMenu(fake);
  allNodes(fake.react.page.tree).filter((node) => ["Ouvrir", "Lire à partir de 0:01"].includes(node.tooltip)).forEach((node) => node.onClick());
  allNodes(fake.react.page.tree).find((node) => node.tooltip === "Retirer").onClick();
  assert.deepEqual(fake.world.commands, ["seek 1000"]);
  assert.equal(fake.world.opened.length, 1);
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
  assert.equal(fake.world.menus.find((menu) => menu.kind === "app").icon, "", "the list has the bar's icon");
});

const daysAgo = (days) => new Date(Date.now() - days * 86400000).toISOString().replace(/\.\d+Z$/, "Z");
const album = (id, name, days, tracks, extra = {}) => ({
  wrapperType: "collection", collectionType: "Album", collectionId: id, collectionName: name, artistName: "Beyoncé",
  releaseDate: daysAgo(days), trackCount: tracks,
  artworkUrl100: `https://is1-ssl.mzstatic.com/image/thumb/a${id}/100x100bb.jpg`,
  collectionViewUrl: `https://music.apple.com/us/album/x/${id}?uo=4`, ...extra,
});
const catalog = (artistName = "Beyoncé") => (url) => {
  if (url.includes("/search?")) return { status: 200, text: JSON.stringify({ results: [{ wrapperType: "artist", artistName, artistId: 123 }] }) };
  return {
    status: 200,
    text: JSON.stringify({
      results: [
        { wrapperType: "artist", artistName: "Beyoncé", artistId: 123 },
        album(1, "Big Album", 20, 12), album(2, "Cuff It - Single", 5, 1), album(3, "Short Thing - EP", 40, 3),
        album(4, "Old Album", 200, 10),
      ],
    }),
  };
};
const knownArtist = () => new Map([["artists", { beyonce: { name: "Beyoncé", plays: 3, last: 1 } }]]);
const flush = async () => { for (let i = 0; i < 30; i++) await settle(); };

// The releases on the page, the large one first; it is a row with a colour of its own.
const releasesOn = (fake) => allNodes(fake.react.page.tree).filter((node) => node.type === "card" || (node.type === "row" && node.background));
const releaseNames = (fake) => releasesOn(fake).map((node) => textsOf(node)[0]);

test("new-releases counts the artists you play and keeps the 50 most listened", () => {
  const fake = featureAmpify("new-releases");
  for (let i = 0; i < 55; i++) fake.emit("trackchange", playing(song("t" + i, "Song", "Artist " + i), 100_000));
  for (let i = 0; i < 3; i++) fake.emit("trackchange", playing(song("x", "Song", "Favorite"), 100_000));
  fake.emit("trackchange", playing(song("n", "Song", ""), 100_000));
  const artists = fake.storage.get("artists");
  assert.equal(Object.keys(artists).length, 50);
  assert.equal(artists.favorite.plays, 3);
  assert.ok(artists["artist 54"], "among equals, the most recent stay");
  assert.equal(artists["artist 0"], undefined);
});

test("play-history's search finds a song by its title, artist or album, without accents", () => {
  const entry = (title, artist, album, at) => ({ title, artist, album, at });
  const now = Date.now();
  const fake = historyAmpify({ stored: new Map([["entries", [entry("Halo", "Beyoncé", "I Am", now), entry("Nights", "Frank Ocean", "Blonde", now - 1), entry("Ivy", "Frank Ocean", "Blonde", now - 2)]]]) });
  const search = (words) => {
    findNodes(fake.draw(), (node) => node.type === "TextField")[0].props.onChange(words);
    return historyTexts(fake.draw());
  };
  assert.ok(search("beyonce").includes("Halo"));
  const texts = search("ocean blonde");
  assert.ok(texts.includes("Nights") && texts.includes("Ivy") && !texts.includes("Halo"));
  assert.ok(search("nothing like it").includes("No song here by that name."));
  assert.ok(search("").includes("Halo") && search("").includes("Ivy"));
});

test("play-history stays under 300 nodes with each song on a day of its own and no cover", () => {
  const entries = Array.from({ length: 200 }, (_, i) => ({ title: "Song " + i, artist: "Artist", album: "Album", catalogId: "1", at: Date.now() - Math.floor(i / 2) * 86400_000 - (i % 2) }));
  const nodes = nodeCount(historyAmpify({ stored: new Map([["entries", entries]]) }).draw());
  assert.ok(nodes < 300, String(nodes));
});

test("play-history plays a song next from its button, by its id or the one in its link, and says when Apple Music refuses", async () => {
  const entries = [{ title: "A", artist: "X", album: "", at: 3, catalogId: "11" },
    { title: "B", artist: "X", album: "", at: 2, link: "https://music.apple.com/us/album/b/123?i=456" }, { title: "C", artist: "X", album: "", at: 1 }];
  const fake = historyAmpify({ stored: new Map([["entries", entries]]) });
  const buttons = () => findNodes(fake.draw(), (node) => node.type === "Button" && node.props.icon);
  assert.equal(buttons().length, 2, "no button without an id");
  buttons().forEach((button) => button.props.onClick());
  await settle();
  assert.deepEqual(fake.world.added, [["11", "next"], ["456", "next"]]);
  assert.deepEqual(buttons().map((button) => button.props.tooltip), ["Plays next", "Plays next"]);
  fake.world.takes = false;
  buttons()[0].props.onClick();
  await settle();
  assert.equal(buttons()[0].props.tooltip, "Apple Music did not take this song");
});

test("play-history says which line is the song playing", () => {
  const entries = [{ title: "Halo", artist: "Beyoncé", album: "", at: Date.now() }, { title: "Halo", artist: "Beyoncé", album: "", at: Date.now() - 1000 }];
  const fake = historyAmpify({ stored: new Map([["entries", entries]]) });
  fake.world.state = { playing: true, positionMs: 0, track: { title: "Halo", artist: "Beyoncé" } };
  assert.equal(historyTexts(fake.draw()).filter((text) => text === "Playing").length, 1);
  fake.world.state = { playing: true, positionMs: 0, track: { title: "Other", artist: "Beyoncé" } };
  assert.ok(!historyTexts(fake.draw()).includes("Playing"));
});

test("new-releases asks the catalog for the artist, then their albums, and lists the recent ones newest first", async () => {
  const fake = featureAmpify("new-releases", { storage: knownArtist() });
  fake.world.getAnswer = catalog();
  await flush();
  assert.deepEqual(fake.world.gets, [
    "https://itunes.apple.com/search?term=Beyonc%C3%A9&entity=musicArtist&limit=1&country=us",
    "https://itunes.apple.com/lookup?id=123&entity=album&sort=recent&limit=10&country=us",
  ]);
  assert.equal(fake.storage.get("ids").beyonce.id, 123, "the artist id is cached");
  assert.ok(fake.storage.get("checkedAt") > 0);

  fake.react.mount(fake.context.render);
  assert.deepEqual(releaseNames(fake), ["Cuff It", "Big Album", "Short Thing"], "newest first, the 60-day window");
  const [large, big, short] = releasesOn(fake);
  assert.deepEqual(textsOf(large).slice(1, 2), ["Beyoncé"]);
  assert.match(textsOf(large)[2], /^Single · /);
  assert.match(textsOf(big)[2], /^Album · [A-Z][a-z]{2} \d{1,2}, \d{4}$/);
  assert.match(textsOf(short)[2], /^EP · /);
  const picture = (node) => allNodes(node).find((child) => child.type === "image").src;
  assert.equal(picture(large), "https://is1-ssl.mzstatic.com/image/thumb/a2/600x600bb.jpg");
  assert.match(picture(big), /300x300bb\.jpg$/);
  await flush();
  assert.equal(releasesOn(fake)[0].background, "#780040", "the cover's colour, dark enough for white text");

  allNodes(large).find((node) => node.type === "button").onClick();
  assert.deepEqual(fake.world.opened, ["https://music.apple.com/us/album/x/2"]);
});

test("new-releases looks up each name of a shared credit the catalog does not know as one artist", async () => {
  const shared = new Map([["artists", { "ninho freeze corleone": { name: "Ninho & Freeze Corleone", plays: 3, last: 1 } }]]);
  const fake = featureAmpify("new-releases", { storage: shared });
  const known = { Ninho: 11, "Freeze Corleone": 22 };
  fake.world.getAnswer = (url) => {
    const term = decodeURIComponent((url.match(/term=([^&]+)/) || [])[1] || "");
    if (url.includes("/search?")) {
      const results = known[term] ? [{ wrapperType: "artist", artistName: term, artistId: known[term] }] : [];
      return { status: 200, text: JSON.stringify({ results }) };
    }
    const id = Number(url.match(/id=(\d+)/)[1]);
    return { status: 200, text: JSON.stringify({ results: [album(id, "Joint Album", 5, 12)] }) };
  };
  await flush();
  const searched = fake.world.gets.filter((url) => url.includes("/search?")).map((url) => decodeURIComponent(url.match(/term=([^&]+)/)[1]));
  assert.deepEqual(searched, ["Ninho & Freeze Corleone", "Ninho", "Freeze Corleone"]);
  assert.equal(fake.storage.get("ids").ninho.id, 11);
  assert.equal(fake.storage.get("releases").length, 2);
});

test("new-releases shows in large the recent release of the artist you play the most, and this week on its own", async () => {
  const release = (id, artist, daysAgo) => ({ id, name: "R" + id, artist, date: new Date(Date.now() - daysAgo * 86400_000).toISOString(), kind: "album", cover: "", url: "" });
  const artists = { big: { name: "Big", plays: 90, last: 1 }, small: { name: "Small", plays: 2, last: 1 } };
  const page = (releases) => {
    const fake = featureAmpify("new-releases", { storage: new Map([["artists", artists], ["checkedAt", Date.now()], ["releases", releases]]) });
    fake.react.mount(fake.context.render);
    return { names: releaseNames(fake), titles: textsOf(fake.react.page.tree).filter((text) => /^(This week|Earlier)$/.test(text)), tree: fake.react.page.tree };
  };
  const few = page([release(1, "Small", 1), release(2, "Small", 3), release(3, "Big", 10), release(4, "Big", 30)]);
  assert.deepEqual(few.names, ["R3", "R1", "R2", "R4"], "Big's of 10 days ago, not the one of last month");
  assert.deepEqual(few.titles, [], "two releases make no shelf of their own");
  const week = page([1, 2, 3, 4].map((id) => release(id, "Small", id)).concat(release(5, "Small", 20)));
  assert.deepEqual(week.titles, ["This week", "Earlier"]);
  const full = page(Array.from({ length: 80 }, (_, id) => ({ ...release(id, "Small", 1 + id / 4), cover: "https://x.mzstatic.com/300x300bb.jpg" })));
  assert.ok(allNodes(full.tree).length <= 300, "the interface takes 300 nodes at most: " + allNodes(full.tree).length);
});

test("new-releases stays drawable with the longest names, old and new", async () => {
  const long = "An Endless Name ".repeat(30);
  const release = (id, daysAgo) => ({ id, name: id + long, artist: long, date: new Date(Date.now() - daysAgo * 86400_000).toISOString(), kind: "album", cover: "", url: "" });
  const storage = new Map([["artists", { a: { name: "A", plays: 5, last: 1 } }], ["ids", { a: { id: 11, at: Date.now() } }], ["releases", [release(1, 1), release(2, 20), release(3, -9)]]]);
  const fake = featureAmpify("new-releases", { storage });
  fake.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [{ wrapperType: "collection", collectionType: "Album", collectionId: 4,
    collectionName: 4 + long, artistName: long, trackCount: 12, releaseDate: new Date(Date.now() - 86400_000).toISOString() }] }) });
  const check = () => {
    for (const node of allNodes(fake.react.page.tree)) {
      for (const value of Object.values(node)) if (typeof value === "string") assert.ok([...value].length <= 500, "a text of " + [...value].length);
    }
  };
  fake.react.mount(fake.context.render);
  check();
  await fake.context.refresh();
  await flush();
  assert.equal(fake.storage.get("releases").length, 4);
  check();
});

test("new-releases marks what came out since the last visit, and shelves what is announced", () => {
  const DAY = 86400_000;
  const at = (days) => new Date(Date.now() + days * DAY).toISOString();
  const release = (id, days, more = {}) => ({ id, name: "R" + id, artist: "A", date: at(days), kind: "album", cover: "", url: "https://music.apple.com/us/album/x/" + id, ...more });
  const releases = [release(1, -1), release(2, -5), release(3, -6, { found: Date.now() - DAY }), release(4, -40, { found: Date.now() - DAY }), release(5, 30), release(6, 9)];
  const page = (visits) => {
    const storage = new Map([["artists", { a: { name: "A", plays: 1, last: 1 } }], ["checkedAt", Date.now()], ["releases", releases], ["visits", visits]]);
    const fake = featureAmpify("new-releases", { storage });
    fake.react.mount(fake.context.render);
    const texts = textsOf(fake.react.page.tree);
    const marked = releasesOn(fake).filter((node) => textsOf(node).some((text) => text.startsWith("New · "))).map((node) => textsOf(node)[0]);
    return { marked, texts, soon: texts.slice(texts.indexOf("Coming soon") + 1), visits: storage.get("visits") };
  };
  const last = Date.now() - 3 * DAY;
  const back = page({ last, before: 5 });
  assert.deepEqual(back.marked, ["R1", "R3"], "out since, or seen since; not an old album of an artist played since");
  assert.deepEqual(back.soon.filter((text) => /^R\d/.test(text)), ["R6", "R5"], "the next one first");
  assert.equal(back.visits.before, last);
  assert.deepEqual(page({ last: Date.now() - 60_000, before: last }).marked, ["R1", "R3"], "the same visit a minute later");
  assert.deepEqual(page({ last: 0, before: 0 }).marked, [], "nothing is new at the first visit");
});

test("new-releases lists once an album Apple has in two versions", () => {
  const release = (id, name, daysAgo) => ({ id, name, artist: "A", date: new Date(Date.now() - daysAgo * 86400_000).toISOString(), kind: "album", cover: "", url: "" });
  const storage = new Map([["artists", { a: { name: "A", plays: 1, last: 1 } }], ["checkedAt", Date.now()],
    ["releases", [release(1, "Same", 3), release(2, "SAME", 2), release(3, "Same (Deluxe)", 1)]]]);
  const fake = featureAmpify("new-releases", { storage });
  fake.react.mount(fake.context.render);
  assert.deepEqual(releaseNames(fake), ["Same (Deluxe)", "SAME"]);
});

test("new-releases follows the period and singles choices on its page", async () => {
  const fake = featureAmpify("new-releases", { storage: knownArtist() });
  fake.world.getAnswer = catalog();
  await flush();
  fake.react.mount(fake.context.render);
  const names = () => releaseNames(fake);

  allNodes(fake.react.page.tree).find((node) => node.type === "tabs").onChange("30");
  assert.deepEqual(names(), ["Cuff It", "Big Album"]);
  allNodes(fake.react.page.tree).find((node) => node.type === "toggle").onChange(false);
  assert.deepEqual(names(), ["Big Album"]);
  allNodes(fake.react.page.tree).find((node) => node.type === "tabs").onChange("90");
  assert.deepEqual(names(), ["Big Album", "Short Thing"]);
  assert.deepEqual(fake.storage.get("prefs"), { days: 90, singles: false });
});

test("new-releases uses the storefront of the language, and says so when it has no artist or nothing new", async () => {
  const french = featureAmpify("new-releases", { storage: knownArtist(), language: "fr" });
  french.world.getAnswer = catalog();
  await flush();
  assert.match(french.world.gets[0], /country=fr$/);
  const portuguese = featureAmpify("new-releases", { storage: knownArtist(), language: "pt" });
  portuguese.world.getAnswer = catalog();
  await flush();
  assert.match(portuguese.world.gets[0], /country=br$/);

  const empty = featureAmpify("new-releases");
  empty.react.mount(empty.context.render);
  assert.ok(textsOf(empty.react.page.tree).some((text) => /No artist yet/.test(text)));

  const quiet = featureAmpify("new-releases", { storage: knownArtist() });
  quiet.world.getAnswer = () => ({ status: 200, text: JSON.stringify({ results: [{ artistName: "Beyoncé", artistId: 123 }] }) });
  await flush();
  quiet.react.mount(quiet.context.render);
  assert.ok(textsOf(quiet.react.page.tree).includes("Nothing new from your artists in the last 60 days."));
});

test("new-releases ignores a search hit that is another artist, and retries after a failure", async () => {
  const fake = featureAmpify("new-releases", { storage: knownArtist() });
  fake.world.getAnswer = catalog("Someone Else");
  await flush();
  assert.equal(fake.world.gets.length, 1, "no album request for a stranger");
  assert.equal(fake.storage.get("ids").beyonce.id, 0);

  const down = featureAmpify("new-releases", { storage: knownArtist() });
  await flush();
  assert.equal(down.storage.get("checkedAt"), undefined, "a check where nothing answered does not count");
  assert.equal(down.storage.get("ids"), undefined);
  down.react.mount(down.context.render);
  await flush();  // opening the page asks again
  assert.equal(down.world.gets.length, 2);
  assert.ok(textsOf(down.react.page.tree).includes("Apple's catalog did not answer. Try again later."));
});

test("new-releases checks once a day, or when the page opens on data older than 12 hours", async () => {
  const recent = new Map([...knownArtist(), ["checkedAt", Date.now() - 3600_000], ["releases", []]]);
  const fresh = featureAmpify("new-releases", { storage: recent });
  fresh.world.getAnswer = catalog();
  await flush();
  fresh.react.mount(fresh.context.render);
  await flush();
  assert.equal(fresh.world.gets.length, 0, "checked an hour ago: nothing to ask");

  const aged = new Map([...knownArtist(), ["checkedAt", Date.now() - 13 * 3600_000], ["releases", []]]);
  const opened = featureAmpify("new-releases", { storage: aged });
  opened.world.getAnswer = catalog();
  await flush();
  assert.equal(opened.world.gets.length, 0, "13 hours is not a day");
  opened.react.mount(opened.context.render);
  await flush();
  assert.equal(opened.world.gets.length, 2, "opening the page asks");

  const daily = new Map([...knownArtist(), ["checkedAt", Date.now() - 25 * 3600_000]]);
  const start = featureAmpify("new-releases", { storage: daily });
  start.world.getAnswer = catalog();
  await flush();
  assert.equal(start.world.gets.length, 2, "a day old: asked at start");
  assert.equal(start.world.intervals[0].ms, 3600_000);
  start.world.stops.forEach((stop) => stop());
  assert.equal(start.world.intervals[0].cleared, true);
});

test("new-releases keeps a few requests in flight and declares exactly the permissions it uses", async () => {
  const names = Array.from({ length: 12 }, (_, i) => ["a" + i, { name: "A" + i, plays: 1, last: i }]);
  const fake = featureAmpify("new-releases", { storage: new Map([["artists", Object.fromEntries(names)]]) });
  fake.world.getAnswer = catalog("A0");
  await flush();
  assert.ok(fake.world.maxInFlight >= 2 && fake.world.maxInFlight <= 3, `in flight: ${fake.world.maxInFlight}`);
  assert.ok(fake.world.gets.length >= 12);

  const single = featureAmpify("new-releases", { storage: knownArtist() });
  single.world.getAnswer = catalog();
  await flush();
  single.react.mount(single.context.render);
  allNodes(single.react.page.tree).find((node) => node.type === "card").onClick();
  single.world.sidebar[0].onClick();
  assert.deepEqual(single.world.navigated, ["/new-releases"]);
  assert.deepEqual([...single.used].sort(), declared(single.manifest));
});

const at = (positionMs, track = song("1", "Riff", "Band"), isPlaying = true) =>
  ({ ...playing(track, 200_000, positionMs), playing: isPlaying });

test("ab-loop marks a start, then an end, and goes back to the start at the end", () => {
  const fake = featureAmpify("ab-loop");
  const button = fake.world.buttons[0];
  assert.equal(button.label, "Loop: mark the start");
  button.onClick();
  assert.equal(fake.world.labels.length, 0, "nothing plays: nothing marked");

  fake.emit("statechange", at(30_000));
  button.onClick();
  assert.deepEqual(fake.world.labels.at(-1), [1, "Loop from 0:30: mark the end"]);
  assert.equal(fake.world.active.get(1), true);
  assert.deepEqual(fake.world.marks.get(1), [0.15, undefined], "A shows on the line");
  fake.emit("statechange", at(30_400));
  button.onClick();
  assert.equal(fake.world.intervals.length, 0, "under a second: the end is not taken");

  fake.emit("statechange", at(45_000));
  button.onClick();
  assert.deepEqual(fake.world.labels.at(-1), [1, "Looping 0:30 to 0:45: stop"]);
  assert.deepEqual(fake.world.marks.get(1), [0.15, 0.225], "A, B and the passage show on the line");
  fake.emit("statechange", at(44_000));
  fake.tick();
  assert.deepEqual(fake.world.commands, []);
  fake.emit("statechange", at(45_100));
  fake.tick();
  assert.deepEqual(fake.world.commands, ["seek 30000"]);
  fake.emit("statechange", at(46_000, song("1", "Riff", "Band"), false));
  fake.tick();
  assert.deepEqual(fake.world.commands, ["seek 30000"], "paused: it waits");

  button.onClick();
  assert.deepEqual(fake.world.labels.at(-1), [1, "Loop: mark the start"]);
  assert.equal(fake.world.active.get(1), false);
  assert.deepEqual(fake.world.marks.get(1), [undefined, undefined], "the line is clear again");
  assert.equal(fake.world.intervals[0].cleared, true);
});

test("ab-loop swaps points marked backwards and stops with another song", () => {
  const fake = featureAmpify("ab-loop", { language: "fr" });
  const button = fake.world.buttons[0];
  fake.emit("statechange", at(90_000));
  button.onClick();
  fake.emit("statechange", at(60_000));
  button.onClick();
  assert.deepEqual(fake.world.labels.at(-1), [1, "Boucle de 1:00 à 1:30 : arrêter"]);
  fake.emit("statechange", at(91_000));
  fake.tick();
  assert.deepEqual(fake.world.commands, ["seek 60000"]);

  fake.emit("trackchange", at(0, song("2", "Other", "Band")));
  assert.deepEqual(fake.world.labels.at(-1), [1, "Boucle : marquer le début"]);
  assert.equal(fake.world.intervals[0].cleared, true);
  fake.world.stops.forEach((stop) => stop());
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

// Time on hover ships with Ampify, in extensions/: it only tells the kernel how long the song playing is.
function fakeHoverTime(state) {
  const dir = join(examples, "..", "extensions", "hover-time");
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const world = { state, readouts: [], handlers: { trackchange: [], statechange: [] } };
  const ampify = {
    player: {
      state: () => (need("player.read"), structuredClone(world.state)),
      on: (event, fn) => (need("player.read"), world.handlers[event].push(fn)),
    },
    ui: { playbar: { readout: (totalMs) => (need("ui.playbar"), world.readouts.push(totalMs)) } },
  };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: ampify });
  const emit = (event, next) => {
    world.state = next;
    for (const fn of world.handlers[event]) fn(structuredClone(next));
  };
  return { world, emit, used, manifest };
}

test("hover-time reads out the length of the song playing and follows the next one", () => {
  const fake = fakeHoverTime(playing(song("t1", "One", "Artist"), 187_000, 30_000));
  assert.deepEqual(fake.world.readouts, [187_000], "the song playing when it starts");
  fake.emit("statechange", playing(song("t1", "One", "Artist"), 187_000, 31_000));
  assert.deepEqual(fake.world.readouts, [187_000], "the same length is not sent again");
  fake.emit("trackchange", playing(song("t2", "Two", "Artist"), 3_729_000));
  assert.deepEqual(fake.world.readouts, [187_000, 3_729_000]);
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("hover-time takes the readout away while no song is loaded, and waits for a length that comes late", () => {
  const fake = fakeHoverTime({ playing: false, positionMs: 0, durationMs: 0, track: null });
  assert.deepEqual(fake.world.readouts, [0], "nothing to read out");
  fake.emit("trackchange", playing(song("t1", "One", "Artist"), 0));
  assert.deepEqual(fake.world.readouts, [0], "a song whose length is not known yet");
  fake.emit("statechange", playing(song("t1", "One", "Artist"), 200_000));
  assert.deepEqual(fake.world.readouts, [0, 200_000]);
  fake.emit("statechange", { playing: false, positionMs: 0, durationMs: 200_000, track: null });
  assert.deepEqual(fake.world.readouts, [0, 200_000, 0], "the queue ended: no song, no readout");
});

// AirPlay remote, in extensions/: a panel over Ampify.airplay, whose kernel side has its own C++ tests.
function fakeAirPlayRemote(devices) {
  const dir = join(examples, "..", "extensions", "airplay-remote");
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const react = fakeReact();
  const world = { devices, calls: [], handlers: {}, buttons: [], active: [], closers: [], rendered: false };
  const call = (name, ...args) => (need("airplay.control"), world.calls.push([name, ...args]), true);
  const airplay = {
    scan: () => (need("airplay.control"), structuredClone(world.devices)),
    pair: (id, pin) => call("pair", id, ...(pin === undefined ? [] : [pin])),
    connect: (id) => call("connect", id),
    disconnect: () => (call("disconnect"), undefined),
    nowPlaying: () => (need("airplay.control"), null),
    play: () => call("play"),
    pause: () => call("pause"),
    playPause: () => call("playPause"),
    next: () => call("next"),
    previous: () => call("previous"),
    setVolume: (percent) => call("setVolume", percent),
    on: (type, fn) => {
      need("airplay.control");
      (world.handlers[type] ??= []).push(fn);
      return () => world.handlers[type].splice(world.handlers[type].indexOf(fn), 1);
    },
  };
  const ui = {
    title: { set: () => need("ui.window") },  // as the kernel: the title is the window's (src/core/natives/ui.cpp)
    playbar: { addButton: (button) => (need("ui.playbar"), world.buttons.push(button), world.buttons.length) },
    setActive: (id, on) => world.active.push([id, on]),
    panel: { onClose: (name, fn) => (need("ui.panel"), world.closers.push([name, fn])) },
  };
  const ReactDOM = {
    createRoot: (target) => {
      assert.equal(target, "panel:airplay");
      return {
        render: (tree) => (need("ui.panel"), world.rendered = true, react.mount(() => tree)),
        unmount: () => { world.rendered = false; react.mount(() => null); },
      };
    },
  };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: { React: react.React, ReactDOM, ui, airplay, i18n: fakeI18n("en") } });
  const emit = (type, event) => (world.handlers[type] ?? []).slice().forEach((fn) => fn({ type, ...event }));
  return { world, page: react.page, emit, used, manifest };
}

const airplayDevice = (id, name, kind, needsPin, extra = {}) =>
  ({ id, name, kind, model: kind === "homepod" ? "AudioAccessory6,1" : "AppleTV14,1", canControl: true, needsPin,
     paired: false, ...extra });

test("airplay-remote pairs an Apple TV with the PIN it shows, then lists it as one to control", () => {
  const fake = fakeAirPlayRemote([airplayDevice("tv", "Living room", "appletv", true)]);
  fake.world.buttons[0].onClick();
  assert.equal(fake.world.rendered, true);
  buttonIn(fake.page.tree, "Pair").onClick();
  assert.deepEqual(fake.world.calls.at(-1), ["pair", "tv"]);
  const pin = allNodes(fake.page.tree).find((node) => node.type === "textfield");
  assert.equal(buttonIn(fake.page.tree, "Send").disabled, true, "no PIN typed yet");
  pin.onChange({ value: "4821" });
  buttonIn(fake.page.tree, "Send").onClick();
  assert.deepEqual(fake.world.calls.at(-1), ["pair", "tv", "4821"]);
  fake.world.devices = [airplayDevice("tv", "Living room", "appletv", true, { paired: true })];
  fake.emit("pairing", { device: "tv", step: "done", error: "" });
  buttonIn(fake.page.tree, "Control");
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("airplay-remote controls a HomePod once connected and lets it go when the panel closes", () => {
  const fake = fakeAirPlayRemote([airplayDevice("hp", "Kitchen", "homepod", false)]);
  fake.world.buttons[0].onClick();
  buttonIn(fake.page.tree, "Control").onClick();
  assert.deepEqual(fake.world.calls.at(-1), ["connect", "hp"]);
  assert.ok(textsOf(fake.page.tree).includes("Connecting…"));
  assert.equal(buttonIn(fake.page.tree, "Play or pause").disabled, true, "nothing to send before the link is up");
  fake.emit("connection", { device: "hp", state: "connected", error: "" });
  fake.emit("nowPlaying", { device: "hp", nowPlaying: { title: "Song", artist: "Artist", album: "Album", state: "playing",
                                                         positionMs: 1000, durationMs: 200_000, volume: 35 } });
  assert.ok(textsOf(fake.page.tree).includes("Song"));
  assert.ok(textsOf(fake.page.tree).includes("Artist · Album"));
  buttonIn(fake.page.tree, "Play or pause").onClick();
  buttonIn(fake.page.tree, "Next").onClick();
  const slider = allNodes(fake.page.tree).find((node) => node.type === "slider");
  assert.equal(slider.value, 35);
  slider.onChange({ value: "60" });
  assert.deepEqual(fake.world.calls.slice(-3), [["playPause"], ["next"], ["setVolume", 60]]);
  fake.world.closers[0][1]();
  assert.deepEqual(fake.world.calls.at(-1), ["disconnect"]);
});

test("airplay-remote says why a connection failed and goes back to the devices", () => {
  const fake = fakeAirPlayRemote([airplayDevice("hp", "Kitchen", "homepod", false)]);
  fake.world.buttons[0].onClick();
  buttonIn(fake.page.tree, "Control").onClick();
  fake.emit("connection", { device: "hp", state: "failed", error: "the device did not accept the connection" });
  assert.ok(textsOf(fake.page.tree).includes("It did not work: the device did not accept the connection"));
  buttonIn(fake.page.tree, "Control");
});

// Hi-Res Lossless badge ships with Ampify, in extensions/: it names Apple's badge from the rate of the stream playing.
function fakeHiResBadge(state, language = "en") {
  const dir = join(examples, "..", "extensions", "hi-res-badge");
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const world = { state, badges: [], handlers: { trackchange: [], statechange: [], progress: [] } };
  let texts = {};
  const ampify = {
    i18n: { define: (table) => { texts = table; }, t: (key) => (texts[language] ?? texts.en)[key] },
    player: {
      state: () => (need("player.read"), structuredClone(world.state)),
      on: (event, fn) => (need("player.read"), world.handlers[event].push(fn)),
    },
    ui: { playbar: { audioBadge: (badge) => (need("ui.playbar"), world.badges.push(badge)) } },
  };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: ampify });
  const emit = (event, next) => {
    world.state = next;
    for (const fn of world.handlers[event]) fn(structuredClone(next));
  };
  return { world, emit, used, manifest };
}

const lossless = (id, sampleRate, extra = {}) =>
  ({ ...song(id, id, "Artist"), variantId: "lossless", lossless: true, sampleRate, bitDepth: 0, ...extra });

test("hi-res-badge names the badge Hi-Res above 48 kHz, even when Apple tells the rate late", () => {
  const fake = fakeHiResBadge(playing(lossless("t1", 0), 200_000));
  assert.deepEqual(fake.world.badges, [], "no rate yet: Apple's badge stays");
  fake.emit("progress", playing(lossless("t1", 192_000), 200_000, 3_000));
  assert.equal(fake.world.badges.length, 1);
  assert.equal(fake.world.badges[0].label, "Hi-Res Lossless");
  assert.match(fake.world.badges[0].icon, /^<svg [^>]*viewBox="0 0 15 12">(<path d="[^"]+"\/>)+<\/svg>$/);
  fake.emit("progress", playing(lossless("t1", 192_000), 200_000, 4_000));
  assert.equal(fake.world.badges.length, 1, "the same badge is not asked for again");
  fake.emit("trackchange", playing(lossless("t2", 44_100), 180_000));
  assert.deepEqual(fake.world.badges.at(-1), null, "a 44.1 kHz song gives Apple's badge back");
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("hi-res-badge leaves 48 kHz, AAC and Dolby Atmos to Apple, and trusts Apple's own Hi-Res format", () => {
  const fake = fakeHiResBadge(playing(lossless("t1", 48_000), 200_000), "fr");
  fake.emit("trackchange", playing({ ...lossless("t2", 0), lossless: false }, 200_000));
  fake.emit("trackchange", playing(lossless("t3", 96_000, { atmos: true }), 200_000));
  assert.deepEqual(fake.world.badges, []);
  fake.emit("trackchange", playing(lossless("t4", 0, { variantId: "hi-res-lossless" }), 200_000));
  assert.equal(fake.world.badges[0].label, "Lossless haute qualité", "Apple's own French words");
  fake.emit("statechange", { playing: false, positionMs: 0, durationMs: 0, track: null });
  assert.deepEqual(fake.world.badges.at(-1), null, "nothing playing");
});

// Queue flow ships with Ampify, in extensions/: it reorders Apple's queue from Apple's analysis of the songs.
function fakeQueueFlow({ items, analyses, state, refuseMoves = false, refuseAfter = Infinity, music = true }) {
  const dir = join(examples, "..", "extensions", "queue-flow");
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const world = { items: structuredClone(items), moves: [], notes: [], labels: [], active: [], click: null,
                  handlers: { trackchange: [] }, asked: [], refuseAfter };
  // Apple's queue: an entry moved goes right before the other one.
  const move = (id, before) => {
    need("player.control");
    if (refuseMoves || world.moves.length >= world.refuseAfter) return false;
    world.moves.push([id, before]);
    const list = world.items;
    const from = list.findIndex((item) => item.id === id);
    const [entry] = list.splice(from, 1);
    list.splice(list.findIndex((item) => item.id === before), 0, entry);
    return true;
  };
  const ampify = {
    i18n: { define: () => {}, t: (key, values) => key + (values && values.count !== undefined ? ":" + values.count : "") },
    log: () => {},
    notify: (note) => (need("notifications"), world.notes.push(note.text)),
    player: {
      state: () => (need("player.read"), structuredClone(state)),
      on: (event, fn) => (need("player.read"), world.handlers[event].push(fn)),
      queue: { list: () => (need("player.read"), { items: structuredClone(world.items) }), move },
    },
    ui: {
      playbar: { addButton: (options) => (need("ui.playbar"), (world.click = options.onClick), 7) },
      setLabel: (id, label) => world.labels.push(label),
      setActive: (id, on) => world.active.push(on),
    },
  };
  if (music) {
    ampify.music = { analysis: async (ids) => (need("player.read"), world.asked.push(...ids),
                                               Object.fromEntries(ids.filter((id) => analyses[id]).map((id) => [id, analyses[id]]))) };
  }
  const context = { Ampify: ampify };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), context);
  return { world, context, used, manifest };
}

// A song as Apple's analysis describes it, the same at both ends.
const analysed = (bpm, tonic, mode, energy) => ({
  bpm: { beginning: bpm, main: bpm, ending: bpm },
  key: { beginning: { tonic, mode }, main: { tonic, mode }, ending: { tonic, mode } },
  energy: { beginning: energy, main: energy, ending: energy },
  loudness: { beginning: { value: -10 }, main: { value: -10 }, ending: { value: -10 } },
  vocalActivity: [],
});

test("queue-flow reads tempos and keys as a DJ does", () => {
  const { context } = fakeQueueFlow({ items: [], analyses: {}, state: { track: null } });
  assert.equal(context.tempoGap(120, 60), 0, "half tempo counts as the same");
  assert.ok(Math.abs(context.tempoGap(100, 108) - 0.08) < 1e-9);
  assert.deepEqual({ ...context.camelot({ tonic: "C", mode: "major" }) }, { number: 8, minor: false });
  assert.deepEqual({ ...context.camelot({ tonic: "A", mode: "minor" }) }, { number: 8, minor: true });
  assert.deepEqual({ ...context.camelot({ tonic: "F#", mode: "major" }) }, { number: 2, minor: false });
  assert.equal(context.camelot({ tonic: "H", mode: "major" }), null);
  const c = context.camelot({ tonic: "C", mode: "major" });
  assert.equal(context.keyDistance(c, context.camelot({ tonic: "G", mode: "major" })), 1);
  assert.equal(context.keyDistance(c, context.camelot({ tonic: "A", mode: "minor" })), 1, "the relative minor");
  assert.equal(context.keyDistance(c, context.camelot({ tonic: "F#", mode: "major" })), 6);
});

test("queue-flow sorts the songs to come by tempo and key, then puts the queue back", async () => {
  const items = [
    { id: "1", section: "current", catalogId: "100", durationMs: 200000 },
    { id: "2", section: "next", catalogId: "200", durationMs: 200000 },
    { id: "3", section: "next", catalogId: "300", durationMs: 200000 },
    { id: "4", section: "next", catalogId: "400", durationMs: 200000 },
    { id: "5", section: "autoplay", catalogId: "500", durationMs: 200000 },
  ];
  const analyses = {
    100: analysed(120, "C", "major", 0.5),
    200: analysed(90, "F#", "major", 0.9),   // far from everything
    300: analysed(122, "G", "major", 0.55),  // right after the current song
    400: analysed(124, "D", "major", 0.6),   // then this one
  };
  const fake = fakeQueueFlow({ items, analyses, state: { track: { catalogId: "100" }, durationMs: 200000 } });
  fake.world.click();
  await settle();
  await settle();
  assert.deepEqual(fake.world.items.map((item) => item.id), ["1", "3", "4", "2", "5"], "autoplay is left alone");
  assert.deepEqual([...fake.world.asked].sort(), ["100", "200", "300", "400"]);
  assert.equal(fake.world.notes.at(-1), "sorted:3");
  assert.equal(fake.world.active.at(-1), true);
  assert.equal(fake.world.labels.at(-1), "restore");

  fake.world.click();
  await settle();
  await settle();
  assert.deepEqual(fake.world.items.map((item) => item.id), ["1", "2", "3", "4", "5"]);
  assert.equal(fake.world.notes.at(-1), "restored");
  assert.equal(fake.world.active.at(-1), false);
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("queue-flow sorts what is still to come when a song starts during the analysis", async () => {
  const items = ["current", "next", "next", "next", "next"].map((section, i) => ({ id: String(i + 1), section, catalogId: String(i + 1) }));
  const analyses = { 1: analysed(120, "C", "major", 0.5), 2: analysed(122, "G", "major", 0.55),
                     3: analysed(90, "F#", "major", 0.9), 4: analysed(124, "D", "major", 0.6), 5: analysed(126, "A", "major", 0.6) };
  const fake = fakeQueueFlow({ items, analyses, state: { track: { catalogId: "1" }, durationMs: 200000 } });
  fake.world.click();
  fake.world.items.shift();  // the song ends while Apple answers: the next one plays
  fake.world.items[0].section = "current";
  await settle();
  await settle();
  assert.ok(fake.world.moves.every(([id, before]) => id !== "2" && before !== "2"), "the song playing is not moved");
  assert.equal(fake.world.notes.at(-1), "sorted:3");
});

test("queue-flow can put back a sort Apple stopped halfway", async () => {
  const items = ["current", "next", "next", "next", "next"].map((section, i) => ({ id: String(i + 1), section, catalogId: String(i + 1) }));
  const analyses = { 1: analysed(120, "C", "major", 0.5), 2: analysed(90, "F#", "major", 0.9),
                     3: analysed(122, "G", "major", 0.55), 4: analysed(124, "D", "major", 0.6), 5: analysed(126, "A", "major", 0.6) };
  const fake = fakeQueueFlow({ items, analyses, state: { track: { catalogId: "1" }, durationMs: 200000 }, refuseAfter: 1 });
  fake.world.click();
  await settle();
  await settle();
  assert.match(fake.world.notes.at(-1), /^failed/);
  assert.notDeepEqual(fake.world.items.map((item) => item.id), ["1", "2", "3", "4", "5"], "one move went through");
  assert.equal(fake.world.labels.at(-1), "restore");
  fake.world.refuseAfter = Infinity;
  fake.world.click();
  await settle();
  await settle();
  assert.deepEqual(fake.world.items.map((item) => item.id), ["1", "2", "3", "4", "5"]);
  assert.equal(fake.world.notes.at(-1), "restored");
});

test("queue-flow says why when there is too little to sort, Apple refuses, or Ampify is too old", async () => {
  const few = fakeQueueFlow({ items: [{ id: "1", section: "current" }, { id: "2", section: "next" }], analyses: {},
                             state: { track: null } });
  few.world.click();
  await settle();
  assert.equal(few.world.notes.at(-1), "nothing");

  const items = ["current", "next", "next", "next"].map((section, i) => ({ id: String(i + 1), section, catalogId: "" }));
  const refused = fakeQueueFlow({ items, analyses: {}, state: { track: null }, refuseMoves: true });
  refused.world.click();
  await settle();
  await settle();
  assert.match(refused.world.notes.at(-1), /^failed/);
  assert.equal(refused.world.active.at(-1), false);

  const old = fakeQueueFlow({ items, analyses: {}, state: { track: null }, music: false });
  old.world.click();
  assert.equal(old.world.notes.at(-1), "old");
});

// Explicit or clean ships with Ampify, in extensions/: it plays the version of a song the user wants in place of the
// other one. `twins` is what Apple has: { "<catalog id>": "<catalog id of the other version>" }.
function fakeExplicitFilter(keep, twins = {}, { canAdd = true, canRemove = true, repeat = "off" } = {}) {
  const dir = join(examples, "..", "extensions", "explicit-filter");
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const world = { state: { track: null }, items: [], done: [], notes: [], searches: 0, later: [], every: [], handlers: { trackchange: [], statechange: [] } };
  const ampify = {
    i18n: { define: () => {}, t: (key, values) => key + (values ? ":" + values.rating + ":" + values.song : "") },
    log: () => {},
    config: { get: (key) => (key === "keep" ? keep : undefined) },
    notify: (note) => (need("notifications"), world.notes.push(note.text)),
    music: {
      twin: async (id, rating) => {
        need("player.read");
        world.searches++;
        if (world.offline) throw new Error("no network");
        return twins[id] ? { id: twins[id], title: "Song", artist: "Artist", album: "Album", rating } : null;
      },
    },
    player: {
      state: () => (need("player.read"), structuredClone(world.state)),
      repeat: () => (need("player.read"), repeat),
      on: (event, fn) => (need("player.read"), world.handlers[event].push(fn)),
      next: () => (need("player.control"), world.done.push("next"), true),
      queue: {
        list: () => (need("player.read"), { items: structuredClone(world.items) }),
        add: (id, { position }) => (need("player.control"), world.onAdd?.(), canAdd && world.done.push(`add ${id} ${position}`), canAdd),
        remove: (id) => (need("player.control"), world.done.push(`remove ${id}`), canRemove),
      },
    },
  };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), {
    Ampify: ampify,
    setTimeout: (fn) => world.later.push(fn),
    setInterval: (fn) => world.every.push(fn),
  });
  const emit = async (event, next) => {
    world.state = next;
    for (const fn of world.handlers[event]) fn(structuredClone(next));
    await new Promise((resolve) => setImmediate(resolve));
  };
  return { world, emit, used, manifest };
}

const rated = (entry, catalogId, contentRating) =>
  ({ track: { ...song("t" + entry, "Song", "Artist"), queueItemId: entry, catalogId, contentRating } });

test("explicit-filter plays the explicit version in place of the clean one", async () => {
  const fake = fakeExplicitFilter("Explicit", { 10: "11" });
  await fake.emit("trackchange", rated("1", "10", ""));  // the rating comes a moment later
  assert.deepEqual(fake.world.done, []);
  await fake.emit("statechange", rated("1", "10", "clean"));
  await fake.emit("statechange", rated("1", "10", "clean"));
  assert.deepEqual(fake.world.done, ["add 11 next", "next"], "once per entry");
  assert.deepEqual(fake.world.notes, [], "no notification, and its sound, for each song");
  await fake.emit("trackchange", rated("2", "11", "explicit"));
  await fake.emit("trackchange", rated("1", "10", "clean"));
  assert.equal(fake.world.done.length, 2, "going back to a replaced entry plays it");
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("explicit-filter lets a song play that Apple has in one version only, or that it cannot replace", async () => {
  const alone = fakeExplicitFilter("Explicit");
  await alone.emit("trackchange", rated("1", "10", "clean"));
  assert.deepEqual(alone.world.done, []);
  const refused = fakeExplicitFilter("Explicit", { 10: "11" }, { canAdd: false });
  await refused.emit("trackchange", rated("1", "10", "clean"));
  assert.deepEqual(refused.world.done, []);
  assert.deepEqual(refused.world.notes, []);
});

test("explicit-filter skips once when Apple gives the unwanted version again, and never another song", async () => {
  const again = fakeExplicitFilter("Explicit", { 10: "11", 11: "11" });
  await again.emit("trackchange", rated("1", "10", "clean"));
  await again.emit("trackchange", rated("2", "11", "clean"));
  await again.emit("trackchange", rated("2", "11", "clean"));
  assert.deepEqual(again.world.done, ["add 11 next", "next"]);

  const moved = fakeExplicitFilter("Explicit", { 10: "11" });
  moved.world.onAdd = () => { moved.world.state = rated("5", "50", ""); };
  await moved.emit("trackchange", rated("1", "10", "clean"));
  assert.deepEqual(moved.world.done, ["add 11 next"]);
});

test("explicit-filter replaces a song again when the whole queue comes round, and removes none from it", async () => {
  const fake = fakeExplicitFilter("Explicit", { 10: "11", 20: "21" }, { repeat: "all" });
  fake.world.items = [{ id: "2", section: "next", catalogId: "20" }];
  await fake.emit("trackchange", rated("1", "10", "clean"));
  await fake.emit("trackchange", rated("8", "11", "explicit"));
  await fake.emit("trackchange", rated("1", "10", "clean"));  // back to it
  await fake.emit("trackchange", rated("2", "20", "clean"));
  await fake.emit("trackchange", rated("9", "21", "explicit"));
  await fake.emit("trackchange", rated("1", "10", "clean"));  // the second time round
  assert.deepEqual(fake.world.done, ["add 11 next", "next", "add 21 next", "next", "add 11 next", "next"]);
});

test("explicit-filter changes the next song before it starts", async () => {
  const fake = fakeExplicitFilter("Explicit", { 20: "21" });
  fake.world.items = [{ id: "1", section: "current", catalogId: "10" }, { id: "2", section: "next", catalogId: "20" }];
  await fake.emit("trackchange", rated("1", "10", "explicit"));
  assert.deepEqual(fake.world.done, ["add 21 next", "remove 2"]);
  assert.deepEqual(fake.world.notes, [], "nothing to say about a song nobody heard");
});

test("explicit-filter looks at the next song again once the queue has settled, and before the end", async () => {
  const fake = fakeExplicitFilter("Explicit", { 20: "21", 30: "31" });
  const tick = async (fn) => (fn(), await new Promise((resolve) => setImmediate(resolve)));
  await fake.emit("trackchange", rated("1", "10", "explicit"));  // the queue does not show what comes yet
  assert.deepEqual(fake.world.done, []);
  fake.world.items = [{ id: "2", section: "next", catalogId: "20" }];
  await tick(fake.world.later[0]);
  assert.deepEqual(fake.world.done, ["add 21 next", "remove 2"]);

  fake.world.items = [{ id: "3", section: "next-added", catalogId: "30" }];
  fake.world.state = { ...rated("1", "10", "explicit"), playing: true, positionMs: 60000, durationMs: 180000 };
  await tick(fake.world.every[0]);
  assert.equal(fake.world.done.length, 2, "not before the last seconds");
  fake.world.state.positionMs = 170000;
  await tick(fake.world.every[0]);
  assert.deepEqual(fake.world.done.slice(2), ["add 31 next", "remove 3"]);
});

test("explicit-filter skips the clean version when the explicit one stands beside it", async () => {
  const fake = fakeExplicitFilter("Explicit", { 10: "11" });
  fake.world.items = [{ id: "2", section: "next", catalogId: "11" }];
  await fake.emit("trackchange", rated("1", "10", "clean"));
  await fake.emit("trackchange", rated("2", "11", "explicit"));
  assert.deepEqual(fake.world.done, ["next"]);
});

test("explicit-filter never plays the explicit version twice when the clean one comes after it", async () => {
  const twins = { 10: "11" };
  const clean = [{ id: "3", section: "next", catalogId: "10" }];
  const removed = fakeExplicitFilter("Explicit", twins);
  removed.world.items = clean;
  await removed.emit("trackchange", rated("2", "11", "explicit"));
  assert.deepEqual(removed.world.done, ["remove 3"]);

  for (const options of [{ canRemove: false }, { repeat: "all" }]) {
    const kept = fakeExplicitFilter("Explicit", twins, options);
    kept.world.items = clean;
    await kept.emit("trackchange", rated("2", "11", "explicit"));
    kept.world.items = [];
    await kept.emit("trackchange", rated("3", "10", "clean"));
    assert.deepEqual(kept.world.done.filter((step) => !step.startsWith("remove")), ["next"]);
  }
});

test("explicit-filter skips the clean version that Apple did not take out of the queue", async () => {
  const fake = fakeExplicitFilter("Explicit", { 20: "21" }, { canRemove: false });
  const clean = { id: "2", section: "next", catalogId: "20" };
  fake.world.items = [clean];
  await fake.emit("trackchange", rated("1", "10", "explicit"));
  fake.world.items = [clean];
  await fake.emit("trackchange", rated("9", "21", "explicit"));
  fake.world.items = [];
  await fake.emit("trackchange", rated("2", "20", "clean"));
  assert.deepEqual(fake.world.done.filter((step) => !step.startsWith("remove")), ["add 21 next", "next"]);
});

test("explicit-filter plays the explicit version again when the clean song is clicked again", async () => {
  const fake = fakeExplicitFilter("Explicit", { 10: "11" });
  await fake.emit("trackchange", rated("1", "10", "clean"));
  fake.world.items = [{ id: "2", section: "next", catalogId: "50" }];
  await fake.emit("trackchange", rated("9", "11", "explicit"));
  await fake.emit("trackchange", rated("21", "10", "clean"));
  assert.deepEqual(fake.world.done, ["add 11 next", "next", "add 11 next", "next"]);
});

test("explicit-filter counts a song it leaves alone as the one before", async () => {
  const fake = fakeExplicitFilter("Explicit", { 10: "11" });
  await fake.emit("trackchange", rated("1", "11", "explicit"));
  await fake.emit("trackchange", rated("2", "40", "clean"));  // in one version only
  await fake.emit("trackchange", rated("3", "10", "clean"));
  assert.deepEqual(fake.world.done, ["add 11 next", "next"]);
});

test("explicit-filter asks Apple again after it was out of reach", async () => {
  const fake = fakeExplicitFilter("Explicit", { 10: "11" });
  fake.world.offline = true;
  await fake.emit("trackchange", rated("1", "10", "clean"));
  fake.world.offline = false;
  await fake.emit("trackchange", rated("2", "10", "clean"));
  assert.equal(fake.world.searches, 2);
  assert.deepEqual(fake.world.done, ["add 11 next", "next"]);
});

test("explicit-filter set to clean plays the clean version", async () => {
  const fake = fakeExplicitFilter("Clean", { 11: "10" });
  await fake.emit("trackchange", rated("1", "5", "clean"));
  assert.deepEqual(fake.world.done, []);
  await fake.emit("trackchange", rated("2", "11", "explicit"));
  assert.deepEqual(fake.world.done, ["add 10 next", "next"]);
});

test("the site hides the same retired elements as the kernel", () => {
  const root = join(dirname(fileURLToPath(import.meta.url)), "..");
  const site = readFileSync(join(root, "docs", "assets", "site.js"), "utf8");
  const listed = site.match(/RETIRED = new Set\(\[([\s\S]*?)\]\)/)[1].match(/"[a-z0-9-]+"/g).map((id) => id.slice(1, -1));
  const table = readFileSync(join(root, "src", "core", "theme", "retired.cpp"), "utf8");
  const start = table.indexOf("kRetired[] = {");
  const block = table.slice(start, table.indexOf("};", start));
  const retired = [...block.matchAll(/\.id = "([a-z0-9-]+)"/g)].map((m) => m[1]);
  assert.ok(retired.length > 0);
  assert.deepEqual([...new Set(listed)].sort(), [...new Set(retired)].sort());
});

test("the site keeps the cards of its build when no catalog lists an element", async () => {
  const root = join(dirname(fileURLToPath(import.meta.url)), "..");
  // A checkout with CRLF line endings reads the same as one without.
  const site = readFileSync(join(root, "docs", "assets", "site.js"), "utf8").replaceAll("\r\n", "\n");
  const reader = site.match(/ {2}async function readCatalog\(\) \{[\s\S]*?\n {2}\}\n/)[0];
  const read = (answers) => new Function("CATALOGS", "KINDS", "RETIRED", "newestVersion", "tabOf", "fetch", `${reader} return readCatalog();`)(
    Object.keys(answers), ["theme"], new Set(), (item) => item, (item) => item.kind,
    async (url) => ({ ok: true, status: 200, text: async () => answers[url] }));
  const catalog = JSON.stringify({ extensions: [{ id: "ember", kind: "theme", name: "Ember" }] });
  assert.deepEqual((await read({ broken: "{}", good: catalog })).items.map((item) => item.id), ["ember"]);
  await assert.rejects(read({ broken: "{}", empty: '{"extensions": []}' }), /empty: no element/);
});

// Sing ships with Ampify, in extensions/: the playback bar's microphone, a popup, and Ampify.audio.sing behind them.
function fakeSing({ storage = new Map(), language = "en", sing = {} } = {}) {
  const dir = join(examples, "..", "extensions", "sing");
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const granted = new Set(manifest.permissions ?? []);
  const used = new Set();
  const need = (permission) => {
    if (!granted.has(permission)) throw new Error(`PermissionDenied: ${permission}`);
    used.add(permission);
  };
  const react = fakeReact();
  const node = (type) => (props) => react.React.h(type, props);
  const world = {
    sets: [], buttons: [], active: [], listeners: [], stops: [], popups: [], timeouts: new Map(), writes: 0,
    state: { available: null, mode: "off", voice: 0, phase: "off", progress: 0, delay: 0, reason: "none", ...sing },
  };
  let nextTimeout = 1;
  const timers = {
    setTimeout: (fn) => (world.timeouts.set(nextTimeout, fn), nextTimeout++),
    clearTimeout: (id) => world.timeouts.delete(id),
  };
  // The timeouts due run now, as if the slider had rested.
  const rest = () => {
    const due = [...world.timeouts.values()];
    world.timeouts.clear();
    due.forEach((fn) => fn());
  };
  const Ampify = {
    log: () => {},
    onStop: (fn) => world.stops.push(fn),
    i18n: fakeI18n(language),
    storage: {
      get: (key, fallback) => (need("storage"), storage.has(key) ? structuredClone(storage.get(key)) : fallback),
      set: (key, value) => (need("storage"), world.writes++, storage.set(key, structuredClone(value))),
    },
    audio: {
      sing: {
        state: () => (need("audio.sing"), structuredClone(world.state)),
        set: ({ mode, voice, model, music, engine }) => {
          need("audio.sing");
          // An Ampify with a music level (1.5.6) has it in its state, one with engines (1.7.0) its engine; an older
          // one ignores them.
          const withMusic = "music" in world.state ? { music } : {};
          const withEngine = "engine" in world.state ? { engine } : {};
          world.sets.push({ mode, voice, model, ...withMusic, ...withEngine });
          world.state = { ...world.state, mode, voice, model, ...withMusic, ...withEngine };
          return true;
        },
        onChange: (fn) => (need("audio.sing"), world.listeners.push(fn), () => world.listeners.splice(world.listeners.indexOf(fn), 1)),
      },
    },
    ui: {
      playbar: { addButton: (button) => (need("ui.playbar"), world.buttons.push(button), world.buttons.length) },
      setActive: (id, on) => (need("ui.playbar"), world.active.push(on)),
    },
    React: react.React,
    components: {
      ...Object.fromEntries(["Toggle", "Slider", "Tabs", "Text", "Spinner", "Divider"].map((name) => [name, node(name.toLowerCase())])),
      ProgressBar: node("progress"),
    },
    ReactDOM: { createRoot: (target) => (need("ui.popup"), {
      render: (tree) => (world.popups.push(target), react.mount(() => tree)),
      unmount: () => react.mount(() => null),
    }) },
  };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify, ...timers });
  const emit = (next) => {
    world.state = { ...world.state, ...next };
    world.listeners.slice().forEach((fn) => fn(structuredClone(world.state)));
  };
  const open = () => world.buttons[0].onClick();
  const find = (type) => allNodes(react.page.tree).find((child) => child.type === type);
  return { world, manifest, used, storage, react, emit, open, find, rest, Ampify };
}

test("sing offers a microphone on the playback bar that is lit while Sing is asked for", () => {
  const fake = fakeSing();
  assert.equal(fake.world.buttons.length, 1);
  assert.equal(fake.world.buttons[0].icon, "");
  assert.equal(fake.world.active.at(-1), false);
  fake.emit({ mode: "light" });
  assert.equal(fake.world.active.at(-1), true);
  fake.emit({ mode: "off" });
  assert.equal(fake.world.active.at(-1), false);
});

test("sing writes the voice as the slider moves and remembers it", () => {
  const fake = fakeSing();
  fake.open();
  assert.deepEqual(fake.world.popups, ["popup:sing"]);
  fake.find("toggle").onChange(true);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 0.1, model: "standard" }, "default: Studio at a tenth of the voice");
  fake.rest();
  const writes = fake.world.writes;
  fake.find("slider").onChange(55);
  fake.find("slider").onChange(58);
  fake.find("slider").onChange(60);
  assert.deepEqual(fake.world.sets.slice(-2), [{ mode: "studio", voice: 0.58, model: "standard" }, { mode: "studio", voice: 0.6, model: "standard" }]);
  assert.equal(fake.world.writes, writes, "nothing written while the slider moves");
  fake.rest();
  assert.equal(fake.world.writes, writes + 1, "written once it rests");
  assert.deepEqual(fake.storage.get("sing"), { enabled: true, mode: null, model: "standard", engine: "auto", voice: 0.6, solo: false, music: 0 });
  fake.find("tabs").onChange("light");
  assert.deepEqual(fake.world.sets.at(-1), { mode: "light", voice: 0.6, model: "standard" });
  fake.find("toggle").onChange(false);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "off", voice: 0.6, model: "standard" });
  fake.rest();
  assert.equal(fake.storage.get("sing").mode, "light", "the quality chosen stays for the next time");
});

test("sing keeps the singer alone, turning the music down instead, and remembers it", () => {
  const fake = fakeSing({ sing: { music: 1 } });
  fake.open();
  fake.find("toggle").onChange(true);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 0.1, model: "standard", music: 1 }, "karaoke first");
  fake.find("tabs").onChange("solo");
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 1, model: "standard", music: 0 }, "the singer alone");
  fake.find("slider").onChange(20);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 1, model: "standard", music: 0.2 });
  fake.find("tabs").onChange("karaoke");
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 0.1, model: "standard", music: 1 }, "back to karaoke");
  fake.find("tabs").onChange("solo");
  fake.rest();
  assert.deepEqual(fake.storage.get("sing"), { enabled: true, mode: null, model: "standard", engine: "auto", voice: 0.1, solo: true, music: 0.2 });
});

test("sing offers no singer alone on an Ampify without a music level", () => {
  const fake = fakeSing();
  fake.open();
  fake.find("toggle").onChange(true);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 0.1, model: "standard" });
  assert.equal(fake.find("tabs").options[0].value, "light", "the first tabs are the quality's");
});

test("sing picks Light by default when the graphics card cannot run Studio", () => {
  const fake = fakeSing({ sing: { available: false } });
  fake.open();
  fake.find("toggle").onChange(true);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "light", voice: 0.1, model: "standard" });
});

test("sing applies what it remembered when it starts, and nothing when it was off", () => {
  const remembered = fakeSing({ storage: new Map([["sing", { enabled: true, mode: "light", voice: 0.7 }]]) });
  assert.deepEqual(remembered.world.sets, [{ mode: "light", voice: 0.7, model: "standard" }]);
  const off = fakeSing({ storage: new Map([["sing", { enabled: false, mode: "studio", voice: 0.7 }]]) });
  assert.deepEqual(off.world.sets, []);
  const broken = fakeSing({ storage: new Map([["sing", { enabled: true, mode: "loud", voice: "x" }]]) });
  assert.deepEqual(broken.world.sets, [{ mode: "studio", voice: 0.1, model: "standard" }], "a bad saved value falls back to the defaults");
});

test("sing says in plain words how far it is", () => {
  const fake = fakeSing();
  fake.open();
  const status = () => allNodes(fake.react.page.tree).find((node) => node.type === "text" && node.key === "status");
  const has = (type) => Boolean(fake.find(type));
  assert.equal(status(), undefined, "off: the switch says it, no second line");
  fake.emit({ mode: "studio", phase: "downloading", progress: 0.42 });
  assert.equal(status().text, "Downloading 42 %");
  assert.equal(fake.find("progress").value, 42, "a bar fills as the files come in");
  fake.emit({ phase: "loading", progress: 0 });
  assert.equal(status().text, "Getting ready");
  assert.ok(has("spinner") && !has("progress"), "a ring turns while it gets ready");
  fake.emit({ phase: "on" });
  assert.equal(status().text, "On · Studio");
  assert.ok(!has("spinner"));
  fake.emit({ mode: "light" });
  assert.equal(status().text, "On · Light");
  fake.emit({ mode: "studio", phase: "off", reason: "no-graphics-card" });
  assert.equal(status().text, "Studio needs a graphics card");
  assert.ok(status().color, "a reason stands out in colour");
  fake.emit({ phase: "failed", reason: "download-failed" });
  assert.equal(status().text, "The download failed");
  fake.emit({ phase: "off", reason: "dolby-atmos" });
  assert.equal(status().text, "Dolby Atmos songs need the Studio quality");
  fake.emit({ mode: "light", phase: "on", reason: "too-slow" });
  assert.equal(status().text, "Studio is too slow on this PC, Light plays instead", "a card too slow says so, not just On");
  fake.emit({ mode: "studio", phase: "on", reason: "sample-rate" });
  assert.equal(status().text, "Studio cannot play at this output's sample rate, Light plays instead");
});

test("sing shows the voice in per cent and says what each quality does, and the download it needs", () => {
  const fake = fakeSing({ sing: { installed: false, downloadSize: 58_400_000 } });
  fake.open();
  assert.equal(fake.find("slider").label, "Singer's voice");
  assert.equal(fake.find("slider").unit, " %");
  const texts = () => textsOf(fake.react.page.tree);
  assert.ok(texts().includes("First use downloads 58 MB."), texts().join(" | "));
  fake.emit({ installed: true });
  assert.ok(!texts().some((text) => text.includes("downloads")), "nothing to download once the files are there");
  fake.find("tabs").onChange("light");
  assert.ok(texts().some((text) => text.includes("processor")), "Light says it runs on the processor");
});

test("sing turns itself off when it stops, keeps the choice, declares exactly the permissions it uses, and speaks French", () => {
  const fake = fakeSing({ language: "fr" });
  fake.open();
  fake.find("toggle").onChange(true);
  fake.world.stops.forEach((fn) => fn());
  assert.equal(fake.world.sets.at(-1).mode, "off");
  assert.equal(fake.world.listeners.length, 0, "no listener left");
  assert.equal(fake.storage.get("sing").enabled, true, "stopping does not forget that it was on");
  assert.equal(fake.world.buttons[0].label, "Chanter");
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("sing offers Studio's two models, says what the precise one asks of the PC, and remembers the choice", () => {
  const fake = fakeSing();
  fake.open();
  fake.find("toggle").onChange(true);
  const models = () => allNodes(fake.react.page.tree).find((node) => node.type === "tabs" && node.key === "model");
  const texts = () => textsOf(fake.react.page.tree);
  assert.equal(models().value, "standard", "the standard model by default");
  models().onChange("precise");
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 0.1, model: "precise" });
  assert.ok(texts().some((text) => text.includes("RTX 2060")), texts().join(" | "));
  fake.rest();
  assert.equal(fake.storage.get("sing").model, "precise");
  fake.find("tabs").onChange("light");
  assert.equal(models(), undefined, "Light has no model to choose");
  const again = fakeSing({ storage: new Map([["sing", { enabled: true, mode: "studio", model: "precise", voice: 0.2 }]]) });
  assert.deepEqual(again.world.sets, [{ mode: "studio", voice: 0.2, model: "precise" }]);
});

test("sing offers the engine on an NVIDIA card, says which one runs and how fast, and remembers it", () => {
  const nvidia = { music: 1, engine: "auto", running: null, windowMs: 0, engineNote: "none", nvidia: true };
  const fake = fakeSing({ sing: nvidia });
  fake.open();
  fake.find("toggle").onChange(true);
  assert.deepEqual(fake.world.sets.at(-1), { mode: "studio", voice: 0.1, model: "standard", music: 1, engine: "auto" });
  const engines = () => allNodes(fake.react.page.tree).find((node) => node.type === "tabs" && node.key === "engine");
  const texts = () => textsOf(fake.react.page.tree);
  assert.deepEqual(Array.from(engines().options, (option) => option.label), ["Auto", "DirectML", "CUDA", "TensorRT"]);
  assert.ok(texts().some((text) => text.includes("fastest engine already downloaded")), texts().join(" | "));
  engines().onChange("tensorrt");
  assert.equal(fake.world.sets.at(-1).engine, "tensorrt");
  fake.emit({ phase: "loading" });
  assert.ok(texts().some((text) => text.includes("TensorRT is preparing")), texts().join(" | "));
  fake.emit({ phase: "on", running: "cuda", windowMs: 61.4, engineNote: "load-failed" });
  assert.ok(texts().includes("TensorRT is not available here, CUDA runs instead"), texts().join(" | "));
  engines().onChange("auto");
  fake.emit({ phase: "on", running: "tensorrt", windowMs: 59.2, engineNote: "none" });
  assert.ok(texts().includes("TensorRT · computes in 59 ms"), texts().join(" | "));
  engines().onChange("cuda");
  fake.rest();
  assert.equal(fake.storage.get("sing").engine, "cuda");
  const again = fakeSing({ storage: new Map([["sing", { enabled: true, mode: "studio", model: "precise", engine: "cuda", voice: 0.2 }]]), sing: nvidia });
  assert.deepEqual(again.world.sets, [{ mode: "studio", voice: 0.2, model: "precise", music: 1, engine: "cuda" }]);
  const other = fakeSing({ sing: { ...nvidia, nvidia: false } });
  other.open();
  other.find("toggle").onChange(true);
  assert.equal(allNodes(other.react.page.tree).find((node) => node.key === "engine"), undefined, "no engine to choose without NVIDIA");
});

// mini-player: Apple's mini player opened from a shortcut, its window's wishes. animated-cover: the album's animated
// cover over the artwork of the play bar, the full-screen player and the mini player.
const MINI_MASTER = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic112/v4/1f/76/00/P517392561_default.m3u8";
const MINI_VARIANT_486 = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic122/v4/be/42/f8/P517392561_gr210_486x486.m3u8";
const MINI_FILE = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic122/v4/be/42/f8/P517392561_gr210_486x486_-.mp4";

function fakeArtworkExtension(id, { config = {}, catalogId = "1649434280", albumVideo = true, storage = new Map(), catalogStatus = 200, offline = false } = {}) {
  const dir = join(examples, "..", "extensions", id);
  const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
  const settings = Object.fromEntries(manifest.settings.map((setting) => [setting.key, setting.default]));
  Object.assign(settings, config);
  const fake = fakeAmpify(manifest, storage);
  const used = new Set();
  const track = { id: "t-0123456789abcdef", queueItemId: 7, title: "Lavender Haze" };
  const world = {
    binds: [], sets: [], covers: [], toggles: 0, gets: [], listeners: {}, timers: [], catalogId, track, queueTitle: track.title,
    catalogStatus, offline,
  };
  const need = (permission) => {
    used.add(permission);
    if (!(manifest.permissions ?? []).includes(permission)) throw new Error(`PermissionDenied: ${permission}`);
  };
  const answers = {
    "https://music.apple.com/us/browse": '<script src="/assets/index~abc123.js"></script>',
    "https://music.apple.com/assets/index~abc123.js": 'x="eyJhbGciOi.eyJpc3MiOi.c2lnbmF0dXJl"',
    [MINI_MASTER]: [
      "#EXTM3U",
      '#EXT-X-STREAM-INF:BANDWIDTH=330000,CODECS="hvc1.2.20000000.L123.B0",RESOLUTION=360x360',
      "P517392561_hevc_360.m3u8",
      '#EXT-X-STREAM-INF:BANDWIDTH=289000,CODECS="avc1.64001f",RESOLUTION=360x360',
      "P517392561_gr203_360x360.m3u8",
      '#EXT-X-STREAM-INF:BANDWIDTH=800000,CODECS="avc1.64001f",RESOLUTION=486x486',
      "/itunes-assets/HLSMusic122/v4/be/42/f8/P517392561_gr210_486x486.m3u8",
      '#EXT-X-STREAM-INF:BANDWIDTH=2250000,CODECS="avc1.64001f",RESOLUTION=768x768',
      "P517392561_gr240_768x768.m3u8",
    ].join("\n"),
    [MINI_VARIANT_486]: '#EXTM3U\n#EXT-X-MAP:BYTERANGE="896@0",URI="P517392561_gr210_486x486_-.mp4"\n#EXTINF:2.8,\n',
  };
  fake.ampify.config = { get: (key) => settings[key] };
  fake.ampify.i18n = fakeI18n("fr");
  fake.ampify.keyboard = { bind: (keys, fn) => (need("ui.keyboard"), world.binds.push({ keys, fn })) };
  fake.ampify.ui = {
    miniPlayer: {
      set: (options) => (need("ui.fullscreen"), world.sets.push({ ...options })),
      toggle: () => (need("ui.fullscreen"), world.toggles++),
    },
    animatedCover: {
      set: (options) => {
        if (options && options.playbar) need("ui.playbar");
        if (options && (options.fullscreen || options.mini)) need("ui.fullscreen");
        world.covers.push(options && { ...options });
      },
    },
  };
  fake.ampify.player = {
    state: () => (need("player.read"), { playing: true, track: world.track }),
    queue: {
      list: () => (need("player.read"), {
        items: [{ section: "current", title: world.queueTitle, catalogId: world.catalogId }],
      }),
    },
    on: (event, fn) => (need("player.read"), (world.listeners[event] = fn)),
  };
  fake.ampify.http = {
    get: (url, options = {}) => {
      need("network:" + new URL(url).hostname);
      world.gets.push({ url, options });
      if (world.offline) return Promise.resolve({ status: 0, text: "" });
      if (url.startsWith("https://amp-api.music.apple.com/")) {
        const video = { motionDetailSquare: { video: MINI_MASTER, previewFrame: {} } };
        const album = { attributes: albumVideo ? { editorialVideo: video } : {} };
        const body = { data: [{ id: world.catalogId, relationships: { albums: { data: [album] } } }] };
        return Promise.resolve({ status: world.catalogStatus, text: world.catalogStatus === 200 ? JSON.stringify(body) : "" });
      }
      return Promise.resolve(url in answers ? { status: 200, text: answers[url] } : { status: 404, text: "" });
    },
  };
  const storageGet = fake.ampify.storage.get;
  fake.ampify.storage.get = (key, fallback) => (used.add("storage"), storageGet(key, fallback));
  const context = { Ampify: fake.ampify, setTimeout: (fn) => world.timers.push(fn) };
  runIn(readFileSync(join(dir, "main.js"), "utf-8"), context);
  return { ...fake, manifest, world, used };
}

const fakeMiniPlayer = (options) => fakeArtworkExtension("mini-player", options);
const fakeAnimatedCover = (options) => fakeArtworkExtension("animated-cover", options);
const coverShown = (fake) => (fake.world.covers.at(-1) ? fake.world.covers.at(-1).video : null);

test("mini-player opens and closes Apple's mini player from its shortcut, with the window's wishes", async () => {
  const fake = fakeMiniPlayer({ config: { opacity: "80 %" } });
  assert.deepEqual(fake.world.binds.map((bind) => bind.keys), ["Ctrl+Shift+Alt+M"]);
  fake.world.binds[0].fn();
  assert.equal(fake.world.toggles, 1);
  assert.deepEqual(fake.world.sets, [{ opacity: 0.8, favorite: true }]);
  await settle();
  assert.equal(fake.world.gets.length, 0, "the animated cover is the Animated cover extension's");
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("mini-player binds no shortcut when none is chosen, and keeps the window opaque by default", () => {
  const fake = fakeMiniPlayer({ config: { shortcut: "None", favorite: false } });
  assert.equal(fake.world.binds.length, 0);
  assert.deepEqual(fake.world.sets, [{ opacity: 1, favorite: false }]);
});

test("animated-cover plays the cover in every place by default, and asks nothing with every place off", async () => {
  const fake = fakeAnimatedCover();
  for (let i = 0; i < 6; i++) await settle();
  assert.deepEqual(fake.world.covers.at(-1), { video: MINI_FILE, playbar: true, fullscreen: true, mini: true, panel: true, always: false });
  const off = fakeAnimatedCover({ config: { playbar: false, fullscreen: false, mini: false, panel: false } });
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(off.world.gets.length, 0);
  assert.equal(off.world.covers.length, 0);
});

test("animated-cover only names the places that are on", async () => {
  const fake = fakeAnimatedCover({ config: { fullscreen: false, mini: false, panel: false, always: true } });
  for (let i = 0; i < 6; i++) await settle();
  assert.deepEqual(fake.world.covers.at(-1), { video: MINI_FILE, playbar: true, fullscreen: false, mini: false, panel: false, always: true });
});

test("animated-cover finds the album's animated cover, its H.264 file at 486 px, once per song", async () => {
  const fake = fakeAnimatedCover();
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), MINI_FILE);
  const catalog = fake.world.gets.find((get) => get.url.startsWith("https://amp-api.music.apple.com/"));
  assert.ok(catalog.url.includes("/catalog/fr/songs/1649434280?include=albums"), catalog.url);
  assert.equal(catalog.options.headers.Authorization, "Bearer eyJhbGciOi.eyJpc3MiOi.c2lnbmF0dXJl");
  const asked = fake.world.gets.length;
  const covers = fake.world.covers.length;
  fake.world.listeners.trackchange();
  for (let i = 0; i < 3; i++) fake.world.listeners.progress();
  await settle();
  assert.equal(fake.world.gets.length, asked, "the same song is not asked again");
  assert.equal(fake.world.covers.length, covers, "nor its cover sent again");
  assert.deepEqual([...fake.used].sort(), declared(fake.manifest));
});

test("animated-cover waits for Apple's queue to name the new song before looking for its cover", async () => {
  const fake = fakeAnimatedCover({ catalogId: "111" });
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), MINI_FILE);
  // The player has moved on; the queue still names the song before.
  fake.world.track = { id: "t-fedcba9876543210", queueItemId: 8, title: "Anti-Hero" };
  fake.world.catalogId = "222";
  fake.world.listeners.trackchange();
  fake.world.listeners.progress();
  await settle();
  const asked = () => fake.world.gets.filter((get) => get.url.includes("/songs/")).map((get) => /songs\/(\d+)/.exec(get.url)[1]);
  assert.deepEqual(asked(), ["111"], "nothing asked while the queue lags");
  fake.world.queueTitle = "Anti-Hero";
  fake.world.listeners.progress();
  for (let i = 0; i < 6; i++) await settle();
  assert.deepEqual(asked(), ["111", "222"]);
});

test("animated-cover gives up on a queue that never names the song, with Apple's still cover", async () => {
  const fake = fakeAnimatedCover();
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), MINI_FILE);
  // The queue stays on the song before: its cover must not stay on the new song.
  fake.world.track = { id: "t-fedcba9876543210", queueItemId: 8, title: "Anti-Hero" };
  for (let i = 0; i < 20; i++) fake.world.listeners.progress();
  await settle();
  assert.equal(coverShown(fake), null);
  assert.equal(fake.world.gets.filter((get) => get.url.includes("/songs/")).length, 1, "nothing asked for a song not named");
});

test("animated-cover asks the catalog again for a song whose answer was an error", async () => {
  const fake = fakeAnimatedCover({ catalogStatus: 500 });
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), null);
  const songs = () => fake.world.gets.filter((get) => get.url.includes("/songs/")).length;
  assert.equal(songs(), 1);
  // The same song comes back (repeat): the error was not kept as "no cover".
  fake.world.catalogStatus = 200;
  fake.world.track = { ...fake.world.track, queueItemId: 9 };
  fake.world.listeners.trackchange();
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(songs(), 2);
  assert.equal(coverShown(fake), MINI_FILE);
});

test("animated-cover finds the next song's cover when the network was down for the first one", async () => {
  const storage = new Map([["webToken", { token: null, until: 0 }]]);
  const fake = fakeAnimatedCover({ storage, offline: true });
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), null);
  fake.world.offline = false;
  fake.world.track = { ...fake.world.track, queueItemId: 9 };
  fake.world.listeners.trackchange();
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), MINI_FILE);
});

test("animated-cover shows Apple's still cover when nothing plays", async () => {
  const fake = fakeAnimatedCover();
  for (let i = 0; i < 6; i++) await settle();
  assert.equal(coverShown(fake), MINI_FILE);
  fake.world.track = null;
  fake.world.listeners.trackchange();
  assert.equal(fake.world.covers.at(-1), null);
});

// What an element gives Ampify.i18n.define when it starts: every other member of Ampify is a function that does nothing. An
// element made of modules defines its texts in one of them.
async function textsDefined(dir, manifest) {
  const tables = {};
  const define = (messages) => {
    for (const [code, table] of Object.entries(messages)) tables[code] = { ...tables[code], ...table };
  };
  const nothing = new Proxy(() => {}, {
    get: (_, name) => (name === "define" ? define : name === Symbol.toPrimitive ? () => 0 : nothing),
    apply: () => nothing,
  });
  const files = manifest.type === "module" ? readdirSync(dir, { recursive: true }).filter((name) => name.endsWith(".js")) : ["main.js"];
  const defining = files.find((name) => readFileSync(join(dir, name), "utf-8").includes("i18n.define("));
  if (manifest.type !== "module") {
    runIn(readFileSync(join(dir, "main.js"), "utf-8"), { Ampify: nothing, setInterval: () => 0, setTimeout: () => 0 });
  } else if (defining) {
    globalThis.Ampify = nothing;
    await import(pathToFileURL(join(dir, defining)));
    delete globalThis.Ampify;
  }
  assert.equal("en" in tables, Boolean(defining), "the texts of the element were read");
  return tables;
}

// Every element shipped here, so that a new one is checked too.
const shipped = ["apps", "examples", "extensions"].flatMap((group) => readdirSync(join(examples, "..", group))
  .map((name) => group + "/" + name)
  .filter((path) => existsSync(join(examples, "..", path, "manifest.json")) && existsSync(join(examples, "..", path, "main.js"))));

for (const path of shipped) {
  test(`${path} has its name, its description, its settings and every string in all ten languages`, async () => {
    const dir = join(examples, "..", path);
    const manifest = JSON.parse(readFileSync(join(dir, "manifest.json"), "utf-8"));
    const tables = await textsDefined(dir, manifest);
    const settings = (manifest.settings ?? []).map((setting) => setting.key).sort();
    for (const code of languages) {
      const translation = manifest.translations[code];
      assert.ok(translation.name && translation.description, code);
      assert.deepEqual(Object.keys(translation.settings ?? {}).sort(), settings, code);
      assert.deepEqual(Object.keys(tables[code] ?? {}).sort(), Object.keys(tables.en ?? {}).sort(), code);
      for (const [key, text] of Object.entries(tables.en ?? {})) {
        // "{hours} h {minutes} min" reads the same in several languages: only its words count.
        if (text.replace(/\{\w+\}/g, "").length > 20) {
          assert.notEqual(tables[code][key], text, `${code}.${key} is still in English`);
        }
      }
    }
  });
}

test("the Marketplace offers Refresh when its first reading fails", async () => {
  const { world, page } = fakeMarketplace({ catalog: [marketEntry("demo", "extension")], answer: "half an ans" });
  await settle();
  assert.ok(textsOf(page.tree).some((text) => text.startsWith("Cannot read the state of Ampify")));
  world.answer = null;
  buttonIn(page.tree, "Refresh").onClick();
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  assert.ok(cardOf(page, "Demo"), "the second reading shows the catalog");
});

test("an uninstall goes back to the list before the catalog is read again, never later", async () => {
  const held = [];
  const { world, page } = fakeMarketplace({ installed: [marketCopy("demo", "extension")], held });
  held.shift().end();
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  buttonIn(page.tree, "Uninstall").onClick();
  buttonIn(page.tree, "Confirm uninstall").onClick();
  await settle();
  held.shift().end();  // ampify remove
  await settle();
  assert.equal(world.route, "/marketplace", "back as soon as the element is gone");
  assert.ok(textsOf(page.tree).includes("Demo uninstalled"));
  assert.ok(!cardOf(page, "Demo"), "the removed element is not listed meanwhile");

  const visits = world.routes.length;  // the person may be on another page of Apple Music by now
  assert.deepEqual(held.map((call) => call.command), ["market --json"], "one reading, after the removal");
  held.shift().end();
  await settle();
  await settle();
  assert.equal(world.routes.length, visits, "the end of the reading moves nobody");
});

test("Reset in the Marketplace wins over a slider change not written yet", async () => {
  const settings = [{ key: "radius", label: "Corners", type: "number", min: 0, max: 24, default: "8", value: "12" }];
  const { world, page } = fakeMarketplace({ installed: [marketCopy("demo", "extension", [], { settings })] });
  await settle();
  buttonIn(page.tree, "Extensions").onClick();
  openCard(page, "Demo");
  allNodes(page.tree).find((node) => node.type === "slider").onChange(20);
  buttonIn(page.tree, "Reset").onClick();
  await settle();
  world.runTimeouts();
  await settle();
  assert.deepEqual(world.commands, ["settings extension demo radius 8"], "the dragged value is not written after");
  buttonIn(page.tree, "Undo").onClick();
  await settle();
  assert.deepEqual(world.commands.slice(1), ["settings extension demo radius 20"], "what the person had set");
});

test("new-releases does not take a check where most artists got no answer for a whole one", async () => {
  const artist = (name, plays) => [name.toLowerCase(), { name, plays, last: 1 }];
  const storage = new Map([["artists", Object.fromEntries([artist("One", 3), artist("Two", 2), artist("Three", 1)])]]);
  const fake = featureAmpify("new-releases", { storage });
  fake.world.getAnswer = (url) => (/term=One|lookup/.test(url) ? catalog("One")(url) : { status: 0, text: "" });
  await flush();
  assert.equal(fake.storage.get("checkedAt"), undefined, "one answer of three is no check");
  const asked = fake.world.gets.length;
  fake.react.mount(fake.context.render);
  await flush();
  assert.ok(fake.world.gets.length > asked, "opening the page asks again");
  assert.ok(textsOf(fake.react.page.tree).includes("Apple's catalog did not answer. Try again later."));
});

test("new-releases takes a check for done when Apple refuses part of many requests", async () => {
  const artist = (name, plays) => [name.toLowerCase(), { name, plays, last: 1 }];
  const storage = new Map([["artists", Object.fromEntries([artist("One", 3), artist("Two", 2), artist("Three", 1)])]]);
  const fake = featureAmpify("new-releases", { storage });
  fake.world.getAnswer = (url) => (/term=One|lookup/.test(url) ? catalog("One")(url) : { status: 403, text: "" });
  await flush();
  assert.ok(fake.storage.get("checkedAt") > 0, "the same requests would be refused at each hour");
});

test("scrobbler keeps a play until Last.fm has taken it, whatever a 200 answer says", async () => {
  const { manifest, source } = load("scrobbler");
  const play = { artist: "Artist", track: "Title", album: "Album", timestamp: 1_699_999_000, duration: 180 };
  const answers = [
    { status: 200, text: "<html>Sign in to this network</html>" },  // a filter's page in place of Last.fm's answer
    lastfm({ error: 16, message: "Service temporarily unavailable" }),
  ];
  for (const answer of answers) {
    const storage = new Map([["pending", [play]]]);
    const fake = serviceAmpify(manifest, { config: { apiKey: "k", apiSecret: "s", sessionKey: "x" }, storage });
    fake.world.answers = { "track.scrobble": [answer] };
    runIn(source, fake.context);
    await settle();
    await settle();
    assert.deepEqual(storage.get("pending"), [play], answer.text);
    assert.match(fake.world.logs.at(-1), /trying again/);
  }
});

test("listening-stats shows a title, an artist and an album of over 500 characters", () => {
  const long = (word) => word + " 🎵".repeat(300);
  const year = String(new Date().getFullYear());
  const song = { title: long("Title"), artist: long("Artist"), album: long("Album"), plays: 2, ms: 120_000, years: { [year]: [2, 120_000] } };
  const fake = statsAmpify({ stored: new Map([["all", { songs: { "t-1": song } }], ["totals", {}]]), period: year });
  // The kernel refuses the whole page when one of its texts, keys included, is over 500 characters.
  const check = (page) => {
    for (const node of statsNodes(page)) {
      for (const text of [...node.children, ...Object.values(node.props)]) {
        if (typeof text === "string") assert.ok([...text].length <= 500, "a text of " + [...text].length);
      }
    }
    return page;
  };
  const clicks = statsNodes(check(fake.draw())).filter((node) => node.type === "Card" && node.props.onClick);
  assert.equal(clicks.length, 3, "one tile and one line in each of the two lists");
  for (const { props } of clicks) {
    props.onClick();
    check(fake.drawn(fake.world.opened.at(-1)));
  }
});

test("skip-list lists a name made only of signs, and only that one", () => {
  const fake = featureAmpify("skip-list");
  fake.world.menus[0].onClick({ title: "÷", item: { kind: "album", id: "7" } });
  assert.deepEqual(fake.storage.get("entries"), [{ name: "÷", artist: "", kind: "album", id: "7" }]);
  fake.emit("trackchange", playing(song("1", "Eraser", "Ed Sheeran", "×"), 200_000));
  assert.deepEqual(fake.world.commands, [], "another sign is another album");
  fake.emit("trackchange", playing(song("2", "Eraser", "Ed Sheeran", "÷"), 200_000));
  assert.deepEqual(fake.world.commands, ["next"]);

  fake.emit("trackchange", playing(song("3", "?", "Someone"), 200_000));
  fake.world.buttons[0].onClick();
  assert.deepEqual(fake.storage.get("entries").at(-1), { name: "?", artist: "Someone" });
});

// The Song panel, open, over a library and the song playing.
async function openSongPanel(track, tracks) {
  const react = fakeReact();
  const ampify = {
    React: react.React,
    i18n: fakeI18n("en"),
    hooks: { usePlayer: () => ({ track, durationMs: 200000 }) },
    config: { get: () => undefined },
    storage: { get: () => true, set: () => {} },
    library: { tracks: async () => tracks },
    color: { playing: async () => null },
    player: { queue: { list: () => ({ items: [] }) }, seek: () => true },
    activeTheme: () => "",
    log: () => {},
    ui: { title: { set: () => {} }, playbar: { addButton: () => 1 }, setActive: () => {}, panel: { onClose: () => {} } },
    ReactDOM: { createRoot: () => ({ render: (tree) => react.mount(() => tree), unmount: () => {} }) },
  };
  const source = readFileSync(join(examples, "..", "extensions", "song-panel", "main.js"), "utf-8");
  runIn(source, { Ampify: ampify, setTimeout: () => 0, clearTimeout: () => {}, setInterval: () => 0, clearInterval: () => {} });
  await settle();
  return allNodes(react.page.tree).map((node) => node.text).filter((text) => text !== undefined);
}

test("song-panel says nothing about the artist of a song that names none", async () => {
  const file = (title, album) => ({ title, artist: "", albumArtist: "", album, playCount: 3 });
  const texts = await openSongPanel({ id: "1", queueItemId: "q", title: "Voice memo", artist: "", album: "" },
                                    [file("Voice memo", ""), file("Track 01", "Old disc"), file("Track 02", "Old disc")]);
  assert.ok(texts.includes("Voice memo"));
  assert.ok(!texts.some((text) => /in your library|About the artist|Performed by/.test(text)), texts.join(" | "));
});

test("song-panel takes the year and composer from the album playing, not another with the same song", async () => {
  const on = (album, year, composer) => ({ title: "Song", artist: "Artist", albumArtist: "Artist", album, year, composer });
  const texts = await openSongPanel({ id: "1", queueItemId: "q", title: "Song", artist: "Artist", album: "Best Of" },
                                    [on("First Album", 1999, "Early"), on("Best Of", 2015, "Late")]);
  assert.ok(texts.includes("Best Of · 2015"), texts.join(" | "));
  assert.ok(texts.includes("Late"));
});
