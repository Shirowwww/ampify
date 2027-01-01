// Spotify follows (examples/spotify-follow) against a Spotify and a player made up here, on a clock of its own. Node only:
//
//     node --test tools/test_spotify_follow.mjs

import { test } from "node:test";
import assert from "node:assert/strict";

import { sameSong, wordsFor } from "../examples/spotify-follow/match.js";

const HUMBLE = { id: "t-1", title: "HUMBLE.", artist: "Kendrick Lamar", album: "DAMN.", contentRating: "explicit" };
const SICKO = { id: "t-2", title: "SICKO MODE", artist: "Travis Scott", album: "ASTROWORLD", contentRating: "explicit" };
const found = (title, artists, album, more = {}) => ({ uri: "spotify:track:" + title, title, artists: [].concat(artists), album, durationMs: 177000, explicit: true, ...more });
const songs = { "HUMBLE. Kendrick Lamar": [found("HUMBLE.", "Kendrick Lamar", "DAMN.")], "SICKO MODE Travis Scott": [found("SICKO MODE", "Travis Scott", "ASTROWORLD")] };

// A clock the test moves. What waits on a promise goes on between two timers.
function clock(t) {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"], now: 1000000 });
  const settle = async () => { for (let i = 0; i < 60; i++) await Promise.resolve(); };
  return async (seconds) => {
    for (let i = 0; i < seconds * 10; i++) {
      t.mock.timers.tick(100);
      await settle();
    }
  };
}

let copies = 0;
async function following(t, more = {}) {
  const wait = clock(t);
  const did = [];
  const handlers = {};
  const storage = new Map();
  const apple = { playing: true, track: HUMBLE, durationMs: 177000, from: Date.now() };
  const app = { running: true, signedIn: true, premium: true, elsewhere: false, uri: "", playing: false, silent: false, ...more };
  const act = (name, effect) => async (argument) => {
    did.push(argument === undefined ? name : `${name} ${argument}`);
    if (!app.running) return false;
    effect?.(argument);
    return true;
  };
  globalThis.Ampify = {
    log: (line) => assert.fail(line),
    storage: { get: (key, fallback) => storage.get(key) ?? fallback, set: (key, value) => storage.set(key, value), remove: (key) => storage.delete(key) },
    player: {
      on: (event, fn) => { handlers[event] = fn; },
      rate: () => 1,
      state: () => ({ ...apple, positionMs: apple.playing ? Date.now() - apple.from : apple.at }),
    },
    spotify: {
      state: async () => ({ running: app.running, signedIn: app.signedIn, premium: app.premium, elsewhere: app.elsewhere }),
      current: async () => (app.running ? { uri: app.uri, playing: app.playing } : null),
      search: async (words) => { did.push("search"); return songs[words] ?? []; },
      play: act("play", (uri) => { app.uri = uri; app.playing = true; }),
      pause: act("pause", () => { app.playing = false; }),
      resume: act("resume", () => { app.playing = true; }),
      seek: act("seek"),
      mute: act("mute", (silent) => { app.silent = silent; }),
    },
  };
  const { follower } = await import("../examples/spotify-follow/follower.js?" + copies++);
  const phases = [];
  const spotify = follower(() => phases.push(spotify.phase()));
  const apples = (change) => {
    Object.assign(apple, change);
    handlers.statechange();
  };
  const goes = (track, durationMs = 177000) => {
    Object.assign(apple, { track, durationMs, from: Date.now() });
    handlers.trackchange();
  };
  return { wait, did, app, apple, apples, goes, spotify, phases, storage };
}

test("the same recording is found, whatever its edition", () => {
  const track = { title: "Redbone (feat. X)", artist: "Childish Gambino & X", album: "Awaken, My Love!", contentRating: "explicit" };
  assert.equal(wordsFor(track), "Redbone Childish Gambino");
  const other = found("Redbone", "Childish Gambino", "Hits");
  const own = found("Redbone - 2024 Remaster", "Childish Gambino", "Awaken, My Love!", { durationMs: 178000 });
  assert.equal(sameSong(track, 177000, [other, own]), own);
  assert.equal(sameSong({ ...track, title: "(I Can't Get No) Redbone" }, 177000, [found("(I Can’t Get No) Redbone", "Childish Gambino", "")])?.artists[0], "Childish Gambino");
  const clean = found("HUMBLE.", "Kendrick Lamar", "DAMN.", { explicit: false });
  const rough = found("HUMBLE.", "Kendrick Lamar", "DAMN. COLLECTORS EDITION.");
  assert.equal(sameSong(HUMBLE, 177000, [clean, rough]), rough);
});

test("another recording is not taken for it", () => {
  for (const [title, artist, more] of [
    ["HUMBLE. - Live", "Kendrick Lamar"], ["HUMBLE. - Skrillex Remix", "Kendrick Lamar"], ["HUMBLE.", "Karaoke Kings"],
    ["HUMBLE.", "Kendrick Lamar", { durationMs: 190000 }], ["DNA.", "Kendrick Lamar"], ["HUMBLE. (Instrumental)", "Kendrick Lamar"],
  ]) assert.equal(sameSong(HUMBLE, 177000, [found(title, artist, "DAMN.", more)]), null, title);
  const remix = { ...HUMBLE, title: "HUMBLE. (Skrillex Remix)" };
  assert.equal(sameSong(remix, 177000, [found("HUMBLE. - Diplo Remix", "Kendrick Lamar", "")]), null);
  assert.ok(sameSong(remix, 177000, [found("HUMBLE. - Skrillex Remix", "Kendrick Lamar", "")]));
});

test("nothing is asked of Spotify until it is turned on", async (t) => {
  const { wait, did, goes } = await following(t);
  goes(SICKO);
  await wait(30);
  assert.deepEqual(did, []);
});

test("each song is played once, in silence, and stopped before its end", async (t) => {
  const { wait, did, app, goes, spotify } = await following(t);
  spotify.turn(true);
  await wait(2);
  assert.deepEqual(did, ["search", "mute true", "play spotify:track:HUMBLE."]);
  assert.equal(spotify.phase(), "playing");
  await wait(170);
  assert.deepEqual(did.slice(3), []);
  await wait(4);
  assert.deepEqual(did.slice(3), ["pause"]);  // Spotify would go on with a song of its own
  await wait(1);
  goes(SICKO);
  await wait(3);
  assert.deepEqual(did.slice(4), ["search", "play spotify:track:SICKO MODE"]);
  assert.equal(app.silent, true);
});

test("a pause, a jump and a repeat are followed", async (t) => {
  const { wait, did, app, apple, apples, spotify, storage } = await following(t);
  spotify.turn(true);
  await wait(20);
  apples({ playing: false, at: 20000 });
  await wait(4);
  assert.deepEqual(did.slice(3), ["pause", "mute false"]);
  assert.equal(app.silent, false);
  assert.equal(storage.has("silent"), false);
  assert.equal(spotify.phase(), "idle");
  apples({ playing: true, from: Date.now() - 20000 });
  await wait(3);
  assert.deepEqual(did.slice(5), ["mute true", "resume", "seek 21500"]);
  apples({ from: Date.now() - 100000 });
  await wait(3);
  assert.deepEqual(did.slice(8), ["seek 101500"]);
  await wait(74);  // to the end, and again from the start
  apples({ from: Date.now() });
  await wait(3);
  assert.deepEqual(did.slice(9), ["pause", "resume", "seek 1500"]);
  assert.equal(apple.track, HUMBLE);
});

test("songs skipped one after the other start nothing", async (t) => {
  const { wait, did, goes, spotify } = await following(t);
  spotify.turn(true);
  await wait(3);
  for (let i = 0; i < 5; i++) {
    goes(i % 2 ? HUMBLE : { ...SICKO, id: "t-skipped" + i });
    await wait(1);
  }
  goes(SICKO);
  await wait(3);
  assert.deepEqual(did.filter((line) => line.startsWith("play")), ["play spotify:track:HUMBLE.", "play spotify:track:SICKO MODE"]);
});

test("a song Spotify does not have leaves it silent and still, then the next one plays", async (t) => {
  const { wait, did, app, goes, spotify } = await following(t);
  spotify.turn(true);
  await wait(5);
  goes({ ...HUMBLE, id: "t-3", title: "Unknown" });
  await wait(4);
  assert.equal(spotify.phase(), "missing");
  assert.deepEqual([app.playing, app.silent], [false, false]);
  goes(SICKO);
  await wait(3);
  assert.equal(spotify.phase(), "playing");
  assert.equal(did.at(-1), "play spotify:track:SICKO MODE");
});

test("a Spotify taken in hand is heard again and left alone", async (t) => {
  const { wait, did, app, goes, spotify } = await following(t);
  spotify.turn(true);
  await wait(5);
  app.uri = "spotify:track:mine";
  await wait(15);
  assert.equal(spotify.phase(), "yours");
  assert.deepEqual(did.slice(3), ["mute false"]);
  goes(SICKO);
  await wait(20);
  assert.deepEqual(did.slice(4), []);
  spotify.takeBack();
  await wait(3);
  assert.deepEqual(did.slice(4), ["search", "mute true", "play spotify:track:SICKO MODE", "seek 20100"]);
});

test("a Spotify that says it did not play is stopped before it is heard", async (t) => {
  const { wait, did, app, spotify } = await following(t);
  const { play } = Ampify.spotify;
  Ampify.spotify.play = async (uri) => (await play(uri), false);
  spotify.turn(true);
  await wait(4);
  assert.equal(spotify.phase(), "failed");
  assert.deepEqual(did.slice(-2), ["pause", "mute false"]);
  assert.deepEqual([app.playing, app.silent], [false, false]);
});

test("a Spotify slow to begin is waited for in silence", async (t) => {
  const { wait, did, app, spotify } = await following(t);
  const { play } = Ampify.spotify;
  Ampify.spotify.play = async (uri) => {
    await play(uri);
    app.playing = false;
    setTimeout(() => { app.playing = true; }, 6000);
    return true;
  };
  spotify.turn(true);
  await wait(12);
  assert.deepEqual([spotify.phase(), app.silent, did.includes("mute false")], ["playing", true, false]);
});

test("what the user started in Spotify during a pause is not cut", async (t) => {
  const { wait, did, app, apples, spotify } = await following(t);
  spotify.turn(true);
  await wait(10);
  apples({ playing: false, at: 10000 });
  await wait(4);
  Object.assign(app, { uri: "spotify:track:mine", playing: true });
  apples({ playing: true, from: Date.now() - 10000 });
  await wait(3);
  assert.equal(spotify.phase(), "yours");
  assert.deepEqual(did.slice(5), []);
});

test("Spotify says why it cannot follow, and nothing is started", async (t) => {
  for (const [more, phase] of [[{ running: false }, "closed"], [{ signedIn: false }, "signedOut"], [{ premium: false }, "free"], [{ elsewhere: true }, "elsewhere"]]) {
    await t.test(phase, async (part) => {
      const { wait, did, app, spotify } = await following(part, more);
      spotify.turn(true);
      await wait(2);
      assert.equal(spotify.phase(), phase);
      assert.deepEqual(did, []);
      Object.assign(app, { running: true, signedIn: true, premium: true, elsewhere: false });
      await wait(31);
      assert.equal(spotify.phase(), phase === "free" ? "free" : "playing");
    });
  }
});

test("turned off, Spotify stops and is heard again", async (t) => {
  const { wait, app, did, goes, spotify } = await following(t);
  spotify.turn(true);
  await wait(5);
  spotify.turn(false);
  await wait(2);
  assert.deepEqual([spotify.phase(), app.playing, app.silent], ["off", false, false]);
  const count = did.length;
  goes(SICKO);
  await wait(20);
  assert.equal(did.length, count);
});
