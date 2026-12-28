// The plans of the automix extension (extensions/automix/main.js), on songs made up for each case: where a mix
// starts, on which bars, how long it lasts and when there is none. Node only, no dependency:
//
//     node --test tools/test_automix.mjs

import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const source = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "..", "extensions", "automix", "main.js"), "utf8");

// The script's functions, without its loop: Ampify.process is not "engine" here.
function load() {
  const context = { Ampify: { process: "test", log() {}, locale: "en-US" }, setInterval() {}, clearInterval() {} };
  vm.runInNewContext(source, context, { filename: "main.js" });
  return context;
}

const { planMix } = load();
const OPTIONS = { style: "Auto", maxSeconds: 12, albums: true, earliest: 30 };

// Seconds of the current song a plan leaves after its last key (main.js's endRoom): the kernel pauses its second
// player 0.3 s before the end, and a stretched song reads 0.3 s further ahead.
function roomAfter(rate) {
  return 0.4 + (rate === 1 ? 0 : 0.3);
}

// A song of `duration` seconds at `bpm`, four beats a bar from `firstBeat`, loud from `loudFrom` to `loudTo`, or
// with `level(t)` as its loudness curve (dB, one value every half second). `phraseEvery` and `phraseFrom` give it
// Apple's structure: a phrase starts on every `phraseEvery`-th bar from bar `phraseFrom`.
function song({ duration = 200, bpm = 124, firstBeat = 0, loudFrom = 0, loudTo = duration, vocals = [],
                attributes = {}, danceability = 0.8, fadeIn = null, fadeOut = null, level = null, key = null,
                melodicness = 0.7, phraseEvery = 0, phraseFrom = 0, beatAt = null, energy = null } = {}) {
  // beatAt(t, i): the length of the beat that starts at t, the i-th one, when the tempo moves along the song.
  const beats = [];
  for (let t = firstBeat, i = 0; t < duration; t += beatAt ? beatAt(t, i) : 60 / bpm, i++) beats.push(Math.round(t * 1000));
  const bars = beats.filter((_, i) => i % 4 === 0);
  const curve = [];
  for (let t = 0; t < duration; t += 0.5) curve.push(level ? level(t) : t >= loudFrom && t < loudTo ? -8 : -60);
  const score = (i) => {
    if (i % 4 !== 0) return 200;
    return phraseEvery && (i / 4 - phraseFrom) % phraseEvery === 0 ? 700 : 400;
  };
  return {
    duration,
    structure: phraseEvery
      ? { videoEvents: { score: beats.map((_, i) => score(i)), timeInSeconds: beats.map((ms) => ms / 1000 + 0.002) } }
      : null,
    attributes: { name: "Song", albumName: "Album", artistName: "Artist", trackNumber: 1, discNumber: 1,
                  genreNames: ["Electronic"], ...attributes },
    analysis: {
      beats: { beatsInMilliseconds: beats, barsInMilliseconds: bars },
      bpm: { main: bpm, beginning: bpm, ending: bpm },
      ...(danceability === null ? {} : { danceability: { main: danceability, beginning: danceability, ending: danceability } }),
      ...(energy === null ? {} : { energy: { main: energy, beginning: energy, ending: energy } }),
      melodicness: { main: melodicness, beginning: melodicness, ending: melodicness },
      ...(key ? { key: { main: key, beginning: key, ending: key } } : {}),
      loudness: { main: { value: -8 } },
      loudnessCurve: { value: curve },
      fades: { ...(fadeIn ? { fadeIn } : {}), ...(fadeOut ? { fadeOut } : {}) },
      vocalActivity: vocals.map(([from, to]) => ({ startInMilliseconds: from * 1000, endInMilliseconds: to * 1000,
                                                   strength: "very-high" })),
    },
  };
}

// The volumes of a plan at a time of the current song, as the kernel computes them (GainsAt, mix_plan.cpp).
function gainsAt(keys, at) {
  if (!(at > keys[0][0])) return { a: keys[0][1], b: keys[0][2] };
  if (at >= keys.at(-1)[0]) return { a: keys.at(-1)[1], b: keys.at(-1)[2] };
  const next = keys.findIndex((key) => key[0] > at);
  const [from, to] = [keys[next - 1], keys[next]];
  const x = Math.min(1, Math.max(0, (at - from[0]) / (to[0] - from[0])));
  const s = x * x * (3 - 2 * x);
  const between = (p, q) => Math.sqrt(p * p + (q * q - p * p) * s);
  return { a: between(from[1], to[1]), b: between(from[2], to[2]) };
}

// How far the mix falls, at its quietest, below the quieter of the current song just before it and the next song
// just after it, in dB, from the two loudness curves.
function deepestHole(a, b, plan) {
  const level = (s, time) => {
    const curve = s.analysis.loudnessCurve.value;
    return curve[Math.min(curve.length - 1, Math.max(0, Math.floor(time / (s.duration / curve.length))))];
  };
  const first = plan.keys[0][0];
  const last = plan.keys.at(-1)[0];
  let quietest = Infinity;
  for (let t = first; t <= last; t += 0.1) {
    const g = gainsAt(plan.keys, t);
    const power = g.a ** 2 * 10 ** (level(a, t) / 10) + g.b ** 2 * 10 ** (level(b, plan.bStart + t - first) / 10);
    quietest = Math.min(quietest, 10 * Math.log10(power));
  }
  return Math.min(level(a, first - 0.5), level(b, plan.bStart + last - first + 0.5)) - quietest;
}

// The rules the kernel checks before it takes a plan (src/core/automix/mix_plan.cpp, Check).
function assertPlayable(plan, a, b) {
  const keys = plan.keys;
  assert.ok(keys.length >= 2);
  for (let i = 1; i < keys.length; i++) assert.ok(keys[i][0] >= keys[i - 1][0], "keys in time order");
  for (const key of keys) {
    assert.ok(key.length === 3 || key.length === 5, "a time and two volumes, or the lows of both songs as well");
    for (const value of key.slice(1)) assert.ok(value >= 0 && value <= 1, "volumes and lows within 0..1");
  }
  assert.deepEqual(Array.from(keys[0].slice(1, 3)), [1, 0], "B comes in from silence under A at full");
  assert.deepEqual(Array.from(keys.at(-1).slice(1, 3)), [0, 1], "A gone, B full at the end");
  assert.equal(keys.at(-1)[4] ?? 1, 1, "B has its lows at the end");
  const rate = plan.rate ?? 1;
  const span = keys.at(-1)[0] - keys[0][0];
  assert.ok(span > 0 && span <= 60);
  const room = roomAfter(rate);
  assert.ok(a.duration - keys.at(-1)[0] >= room, "the song goes on a little after the mix: the kernel's second player is paused");
  assert.ok(plan.bStart >= 0 && plan.bStart + span / rate < b.duration);
  assert.ok(Math.abs(rate - 1) <= 0.1, "a rate the kernel takes");
  if (rate !== 1) {
    assert.ok(plan.rateFrom < keys[0][0] && keys[0][0] - plan.rateFrom <= 30, "the speed moves before the mix");
  } else {
    assert.equal(plan.rateFrom, undefined);
  }
}

test("the next song of the same album keeps Apple's gapless playback", () => {
  const a = song({ attributes: { trackNumber: 3 } });
  const b = song({ attributes: { trackNumber: 4 } });
  assert.equal(planMix(a, b, OPTIONS).kind, "none");
  assert.equal(planMix(a, b, { ...OPTIONS, albums: false }).kind, "ring");
  const guest = song({ attributes: { trackNumber: 4, artistName: "Artist & Guest" } });
  assert.equal(planMix(a, guest, OPTIONS).kind, "none", "a guest on one of its songs changes nothing");
  const other = song({ attributes: { trackNumber: 4, artistName: "Another" } });
  assert.equal(planMix(a, other, OPTIONS).kind, "ring", "another artist's album of the same name");
});

test("classical music is left alone", () => {
  const a = song({ attributes: { genreNames: ["Classical"] } });
  const b = song({ attributes: { albumName: "Other" } });
  assert.equal(planMix(a, b, OPTIONS).kind, "none");
  // As the stores of other countries give them: a number for classical music, only a name for speech and comedy, and no
  // number at all in Russia.
  const stores = [
    [["Classique", "Musique"], [["5", "34"], ["34", undefined]]], [["Классика", "Музыка"], []],
    [["Comédie", "Musique", "Humour"], [["34", undefined]]], [["En paroles", "Musique"], [["34", undefined]]],
    [["Hörspiele", "Musik"], [["34", undefined]]], [["Livres audio"], []], [["脫口秀", "音樂", "喜劇作品"], [["34", undefined]]],
  ];
  for (const [genreNames, genres] of stores) {
    const local = song({ attributes: { genreNames, genres } });
    assert.equal(planMix(local, b, OPTIONS).kind, "none", genreNames[0]);
    assert.equal(planMix(b, local, OPTIONS).kind, "none", genreNames[0]);
  }
  assert.equal(planMix(song({ attributes: { genreNames: ["Pop", "Musique"], genres: [["14", "34"], ["34", undefined]] } }), b, OPTIONS).kind, "ring");
});

test("songs without Apple's analysis get a six-second crossfade over the song's last seconds", () => {
  const a = { duration: 180 };
  const b = { duration: 200 };
  const result = planMix(a, b, OPTIONS);
  assert.equal(result.kind, "crossfade");
  assert.match(result.why, /no loudness curve/);
  assertPlayable(result.plan, a, b);
  assert.ok(Math.abs(result.plan.keys[1][0] - result.plan.keys[0][0] - 6) < 1e-9);
  assert.equal(result.plan.bStart, 0);
});

test("a crossfade follows the current song's own fade-out, the next song nearly full when it begins", () => {
  const a = song({ fadeOut: { startInMilliseconds: 190000, endInMilliseconds: 198000 } });
  const b = song({ bpm: 138, firstBeat: 2.5, attributes: { albumName: "Other" } });
  const result = planMix(a, b, { ...OPTIONS, style: "Crossfade only" });
  assert.equal(result.kind, "crossfade");
  assertPlayable(result.plan, a, b);
  // the song lasts 200 s: the mix ends with its fade-out, at 198 s
  assert.deepEqual(Array.from(result.plan.keys, (key) => Array.from(key)), [[189, 1, 0], [190, 1, 0.7], [198, 0, 1]]);
});

// Measured on 12/11/2026: a rap song that dies out within a second of its fade-out's start, then a song that fades
// in. A crossfade over the whole fade Apple reports (five seconds) left a hole of 15 dB in the recording.
test("a crossfade leaves no hole when the current song dies out fast and the next one fades in", () => {
  const a = song({
    duration: 167.36, bpm: 143, danceability: 0.76,
    fadeIn: { startInMilliseconds: 0, endInMilliseconds: 2000 },
    fadeOut: { startInMilliseconds: 161600, endInMilliseconds: 166720 },
    level: (t) => (t < 162 ? -8.5 : t < 162.5 ? -11.8 : t < 163 ? -23 : t < 163.5 ? -30.6 : t < 164 ? -38 : -60),
  });
  const b = song({
    duration: 149.48, bpm: 91, attributes: { albumName: "Other" },
    fadeIn: { startInMilliseconds: 320, endInMilliseconds: 2320 },
    level: (t) => [-19.9, -14.5, -11, -10.7, -9.9, -10.6][Math.floor(t * 2)] ?? -10,
  });
  const result = planMix(a, b, { ...OPTIONS, style: "Crossfade only" });
  assert.equal(result.kind, "crossfade");
  assertPlayable(result.plan, a, b);
  assert.ok(result.plan.keys.at(-1)[0] < 163.5, `the mix is over once the song is silent (${result.plan.keys.at(-1)[0]})`);
  assert.ok(Math.abs(result.plan.bStart - 0.32) < 1e-9, "the next song comes in where it is first heard");
  const hole = deepestHole(a, b, result.plan);
  assert.ok(hole < 3, `the mix falls ${hole.toFixed(1)} dB below the quieter song`);
});

test("a mix that would start before the song can prepare it is not planned", () => {
  const a = song({ duration: 60 });
  const b = song({ attributes: { albumName: "Other" } });
  const result = planMix(a, b, { ...OPTIONS, earliest: 59.5 });
  assert.equal(result.kind, "none");
});

// ---- the loop that follows the queue (check()), with a made-up Ampify: songs A and B, no analysis unless given. Albums
// are mixed too, or the songs of a catalog that says nothing would not be.

const flush = () => new Promise((resolve) => setImmediate(resolve));

function follower({ state, schedule, http, clock, stored = {}, cached, config = {}, preferStereo, logs = [] }) {
  const kept = { token: { value: "token", at: clock?.() ?? Date.now() }, ...stored };
  const settings = { style: "Auto", longest: 12, albums: false, stereo: false, ...config };
  const context = {
    Ampify: {
      process: "test", locale: "en-US", log: (text) => logs.push(text),
      config: { get: (key) => settings[key] },
      storage: {
        get: (key, fallback) => (key in kept ? kept[key] : fallback),
        set: (key, value) => { kept[key] = stored[key] = value; },
        remove: (key) => { delete kept[key]; },
      },
      http: { get: http ?? (async () => ({ status: 404, text: "" })) },
      automix: { state, schedule, cancel() {}, ...(preferStereo ? { preferStereo } : {}) },
      ...(cached ? {
        cache: {
          get: (key, fallback) => (cached.has(key) ? structuredClone(cached.get(key)) : fallback),
          set: (key, value) => (cached.set(key, structuredClone(value)), true),
        },
      } : {}),
    },
    setInterval() {}, clearInterval() {},
  };
  if (clock) context.Date = class extends Date { static now() { return clock(); } };
  vm.runInNewContext(source, context, { filename: "main.js" });
  context.settings = settings;
  return context;
}

// Apple's queue: A playing at `time`, B next. Without an analysis the crossfade starts 6.25 s before A ends.
function queue(time, nextDuration = 210, phase = "idle") {
  return {
    available: true, playing: true,
    current: { name: "A", id: "1", storefront: "143442", time, duration: 200 },
    next: { name: "B", id: "2", storefront: "143442", time: 0, duration: nextDuration },
    mix: { phase },
  };
}

async function looks(context, count) {
  for (let i = 0; i < count; i++) {
    context.check();
    await flush();
  }
}

test("a next song whose length is not known yet gets its mix once it is", async () => {
  let nextDuration = 0;
  const sent = [];
  const context = follower({ state: () => queue(160, nextDuration), schedule: (plan) => (sent.push(plan), { ok: true }) });
  await looks(context, 3);
  assert.equal(sent.length, 0);
  nextDuration = 210;
  await looks(context, 3);
  assert.equal(sent.length, 1);
  assert.equal(sent[0].next, "B");
  assert.ok(Math.abs(sent[0].keys[0][0] - 193.6) < 1e-9);  // six seconds, over 0.4 s before the end of 200 s
});

test("a song that repeats mixes into itself, once a round", async () => {
  let time = 160;
  const sent = [];
  const repeating = () => ({ ...queue(time), next: { name: "A", id: "1", storefront: "143442", time: 0, duration: 200 } });
  const context = follower({ state: repeating, schedule: (plan) => (sent.push(plan), { ok: true }) });
  await looks(context, 4);
  assert.deepEqual(sent.map((plan) => plan.next), ["A"]);
  time = 3;  // the mix is over: the song plays again from its start
  await looks(context, 4);
  assert.equal(sent.length, 1, "too early for the next round");
  time = 160;
  await looks(context, 4);
  assert.equal(sent.length, 2);
});

test("a song taken back after it was too late for a mix gets one after all", async () => {
  let time = 195;
  const sent = [];
  const context = follower({ state: () => queue(time), schedule: (plan) => (sent.push(plan), { ok: true }) });
  await looks(context, 3);
  assert.equal(sent.length, 0);
  time = 10;
  await looks(context, 3);
  time = 160;
  await looks(context, 3);
  assert.equal(sent.length, 1);
});

// Two dance songs, their mix on the beat planned from the start of the first, well before its end.
const danceQueue = (time, phase = "idle") => {
  const [a, b] = [paced(2, [0, 40, 80]), paced(1.8, [0, 8, 16, 24], { level: (t) => (t < 28.8 ? -16 : -8) })];
  const entry = ({ attributes, analysis, structure }, id) => ({ attributes, relationships: {
    genres: { data: attributes.genres.map(([genre, parentId]) => ({ id: genre, attributes: { parentId } })) },
    "audio-analysis": { data: [{ attributes: { ...analysis, id } }] }, "flexml-analysis": { data: [{ attributes: structure }] } } });
  const byId = { 1: entry(a, "1"), 2: entry({ ...b, attributes: { ...b.attributes, albumName: "Other" } }, "2") };
  return {
    state: () => ({ ...queue(time.now, 200, time.phase ?? phase), features: [...GLIDE.can] }),
    http: async (url) => ({ status: 200, text: JSON.stringify({ data: [byId[/songs\/(\d)/.exec(url)[1]]] }) }),
  };
};

test("a song moved forward past its mix gets the one there is still room for", async () => {
  const time = { now: 5 };
  const sent = [];
  const context = follower({ ...danceQueue(time), schedule: (plan) => (sent.push(plan), { ok: true }) });
  await looks(context, 3);
  assert.equal(sent.length, 0, "too early");
  const planned = vm.runInContext("decision.plan.keys[0][0]", context);
  assert.ok(planned < 185, `on the beat, at ${planned}`);
  time.now = planned - 5;  // dragged there: too late for that mix
  await looks(context, 4);
  assert.equal(sent.length, 1);
  assert.ok(sent[0].keys[0][0] > time.now + 14, `at ${sent[0].keys[0][0]}`);
  await looks(context, 4);
  assert.equal(sent.length, 1, "and only that one");
});

test("a song moved forward over a mix already handed over gets another", async () => {
  const time = { now: 5 };
  const sent = [];
  const context = follower({ ...danceQueue(time), schedule: (plan) => (sent.push(plan), { ok: true }) });
  await looks(context, 2);
  time.now = vm.runInContext("decision.plan.keys[0][0]", context) - 20;
  await looks(context, 3);
  assert.equal(sent.length, 1);
  time.now += 15;
  time.phase = "failed";  // the kernel calls a mix off when the song is moved
  await looks(context, 2);
  time.phase = "idle";
  await looks(context, 4);
  assert.equal(sent.length, 2);
  assert.ok(sent[1].keys[0][0] > sent[0].keys[0][0]);
});

test("a clock Apple's player loses for a moment is not a song taken back", async () => {
  let looked = 0;
  let phase = "idle";
  const sent = [];
  const context = follower({
    state: () => queue(looked++ % 4 < 2 ? 160 : 0, 210, phase),
    schedule: (plan) => {
      sent.push(plan);
      phase = "failed";
      return { ok: true };
    },
  });
  await looks(context, 40);
  assert.ok(sent.length <= 3, `${sent.length} times`);
});

test("a next song missing for a moment while the catalog answers still gets its mix", async () => {
  let missing = false;
  let answer;
  const answered = new Promise((resolve) => { answer = resolve; });
  const sent = [];
  const context = follower({
    state: () => ({ ...queue(160), ...(missing ? { next: null } : {}) }),
    schedule: (plan) => (sent.push(plan), { ok: true }),
    http: async () => { await answered; return { status: 404, text: "" }; },
  });
  await looks(context, 1);
  missing = true;
  answer();
  await looks(context, 6);
  missing = false;
  await looks(context, 6);
  assert.equal(sent.length, 1);
});

test("a plan the kernel refuses for a passing reason is sent again", async () => {
  const answers = [{ ok: false, reason: "Apple's player is not ready" }, { ok: true }];
  const sent = [];
  const context = follower({ state: () => queue(160), schedule: (plan) => (sent.push(plan), answers.shift() ?? { ok: true }) });
  await looks(context, 6);
  assert.equal(sent.length, 2);
});

test("a plan cancelled by a pause is sent again, three times at most", async () => {
  let phase = "idle";
  const sent = [];
  const context = follower({
    state: () => queue(160, 210, phase),
    schedule: (plan) => {
      sent.push(plan);
      phase = "failed";  // the user paused before the mix every time
      return { ok: true };
    },
  });
  await looks(context, 10);
  assert.equal(sent.length, 3);
});

test("a catalog that fails is asked again later, then the songs mix without its analysis", async () => {
  let now = 1_000_000;
  let asked = 0;
  const sent = [];
  const context = follower({
    state: () => queue(160),
    schedule: (plan) => (sent.push(plan), { ok: true }),
    http: async () => (asked++, { status: 503, text: "" }),
    clock: () => now,
  });
  await looks(context, 5);
  assert.equal(sent.length, 0, "no plan while the catalog may come back");
  const firstRound = asked;
  assert.ok(firstRound >= 1);
  await looks(context, 5);
  assert.equal(asked, firstRound, "not asked again before the pause between tries");
  for (let round = 0; round < 3; round++) {
    now += 16_000;
    await looks(context, 2);
  }
  assert.equal(sent.length, 1, "planned without the analysis after the last try");
});

test("songs the catalog says nothing of are not mixed while albums are kept unmixed", async () => {
  const sent = [];
  const logs = [];
  const run = (state) => looks(follower({ state, schedule: (plan) => (sent.push(plan), { ok: true }), logs, config: { albums: true } }), 4);
  await run(() => queue(160));
  assert.equal(sent.length, 0, "they may follow each other on an album");
  assert.ok(logs.some((line) => line.includes("on an album")), logs.join("\n"));
});

test("a next song from the user's own files is neither looked up nor sent, and said once", async () => {
  const asked = [];
  const sent = [];
  const logs = [];
  const local = () => ({ ...queue(160), next: { name: "B", id: "0", storefront: "143442", time: 0, duration: 210 } });
  const context = follower({ state: local, schedule: (plan) => (sent.push(plan), { ok: true }), logs,
                             http: async (url) => (asked.push(url), { status: 404, text: "" }) });
  await looks(context, 6);
  assert.equal(sent.length, 0, "the kernel would refuse it");
  assert.ok(!asked.some((url) => /songs\/0\b/.test(url)), "no catalog request for song 0");
  assert.deepEqual(logs.filter((line) => line.includes("catalog")), ["No mix into the next song: it is not from Apple Music's catalog"]);
});

test("a song from the user's own files playing now is not looked up in the catalog", async () => {
  const asked = [];
  const local = () => ({ ...queue(160), current: { name: "A", id: "0", storefront: "143442", time: 160, duration: 200 } });
  const context = follower({ state: local, schedule: () => ({ ok: true }),
                             http: async (url) => (asked.push(url), { status: 404, text: "" }) });
  await looks(context, 3);
  assert.ok(asked.length >= 1, "the next song is still looked up");
  assert.ok(!asked.some((url) => /songs\/0\b/.test(url)), "no catalog request for song 0");
});

test("a song's analysis read once is kept on disk and used without the network", async () => {
  const cached = new Map();
  const bars = Array.from({ length: 100 }, (_, i) => i * 2000);
  const entry = (id) => JSON.stringify({ data: [{
    attributes: { name: `Song ${id}`, genreNames: ["Pop"], audioTraits: ["lossless"], artwork: { url: "big" } },
    relationships: { "audio-analysis": { data: [{ attributes: { beats: { barsInMilliseconds: bars } } }] } },
  }] });
  let asked = 0;
  const online = follower({ state: () => queue(160), schedule: () => ({ ok: true }), cached,
                            http: async (url) => (asked++, { status: 200, text: entry(/songs\/(\d+)/.exec(url)[1]) }) });
  await looks(online, 3);
  assert.ok(asked >= 2);
  const kept = cached.get("song:2");
  assert.equal(kept.format, 1);
  assert.deepEqual(kept.song.attributes, { name: "Song 2", genreNames: ["Pop"], audioTraits: ["lossless"] },
                   "only what the plan reads");
  assert.deepEqual(kept.song.analysis.beats.barsInMilliseconds, bars);

  const sent = [];
  const logs = [];
  const offline = follower({ state: () => queue(160), schedule: (plan) => (sent.push(plan), { ok: true }), cached, logs,
                             http: async () => { throw new Error("no network"); } });
  await looks(offline, 4);
  assert.equal(sent.length, 1, "mixed from what was kept");
  assert.ok(logs.some((text) => text.startsWith('Mix into "Song 2"')), logs.join("\n"));
});

test("a song kept without its genres is asked again, and used as it is when that fails", async () => {
  const bars = Array.from({ length: 100 }, (_, i) => i * 2000);
  const old = (id) => ({ format: 1, song: { attributes: { name: `Song ${id}` }, analysis: { beats: { barsInMilliseconds: bars } } } });
  const cached = new Map([["song:1", old(1)], ["song:2", old(2)]]);
  const entry = JSON.stringify({ data: [{ attributes: { name: "Song" }, relationships: {
    "audio-analysis": { data: [{ attributes: { beats: { barsInMilliseconds: bars } } }] },
    genres: { data: [{ id: "17", attributes: { parentId: "34" } }, { id: "34", attributes: {} }] } } }] });
  const sent = [];
  const offline = follower({ state: () => queue(160), schedule: (plan) => (sent.push(plan), { ok: true }), cached,
                             http: async () => { throw new Error("no network"); } });
  await looks(offline, 4);
  assert.equal(sent.length, 1, "mixed from what was kept");
  const short = follower({ state: () => queue(160), schedule: (plan) => (sent.push(plan), { ok: true }), cached,
                           http: async () => ({ status: 200, text: JSON.stringify({ data: [{ attributes: { name: "Song" } }] }) }) });
  await looks(short, 4);
  assert.equal(JSON.stringify(sent[1]), JSON.stringify(sent[0]), "an answer without the analysis does not take its place");
  const online = follower({ state: () => queue(160), schedule: () => ({ ok: true }), cached, http: async () => ({ status: 200, text: entry }) });
  await looks(online, 3);
  assert.equal(JSON.stringify(cached.get("song:2").song.attributes.genres), '[["17","34"],["34",null]]');
});

test("a song read before Apple has its analysis is not kept, so it is asked again", async () => {
  const cached = new Map();
  const entry = JSON.stringify({ data: [{ attributes: { name: "New release" } }] });
  const context = follower({ state: () => queue(160), schedule: () => ({ ok: true }), cached,
                             http: async () => ({ status: 200, text: entry }) });
  await looks(context, 3);
  assert.equal(cached.size, 0);
});

// ---- Dolby Atmos: it goes out as spatial objects, which no mix can take

test("a song that plays in Dolby Atmos is not mixed out of", () => {
  const a = { ...song(), atmos: true };
  const b = song({ attributes: { albumName: "Other" } });
  const result = planMix(a, b, OPTIONS);
  assert.equal(result.kind, "none");
  assert.match(result.why, /Dolby Atmos/);
});

test("a next song with a Dolby Atmos version is mixed into only where such songs play in stereo", () => {
  const a = { ...song(), atmos: false };
  const b = song({ attributes: { albumName: "Other", audioTraits: ["atmos", "lossless"] } });
  assert.equal(planMix(a, b, OPTIONS).kind, "none", "not known yet: it may well play in Dolby Atmos");
  assert.match(planMix(a, b, OPTIONS).why, /Dolby Atmos/);
  assert.equal(planMix(a, b, { ...OPTIONS, atmosPlays: true }).kind, "none");
  assert.notEqual(planMix(a, b, { ...OPTIONS, atmosPlays: false }).kind, "none");
});

test("a kernel that mixes Dolby Atmos takes songs in it, out of and into", () => {
  const atmos = { ...OPTIONS, can: new Set(["atmos"]) };
  const b = song({ attributes: { albumName: "Other", audioTraits: ["atmos"] } });
  assert.notEqual(planMix({ ...song(), atmos: true }, b, atmos).kind, "none");
  assert.notEqual(planMix({ ...song(), atmos: false }, b, atmos).kind, "none");
  assert.notEqual(planMix({ ...song(), atmos: true }, song({ attributes: { albumName: "Other" } }), atmos).kind, "none");
});

test("what a song with a Dolby Atmos version plays in is remembered for the next ones", async () => {
  const stored = {};
  const sent = [];
  let atmos = null;  // Apple's player has not loaded the song yet
  const catalog = async () => ({ status: 200, text: JSON.stringify({ data: [{ attributes: { audioTraits: ["atmos"] } }] }) });
  const state = () => ({ ...queue(160), current: { ...queue(160).current, atmos } });
  const context = follower({ state, schedule: (plan) => (sent.push(plan), { ok: true }), http: catalog, stored });
  await looks(context, 3);
  assert.equal(sent.length, 0, "both songs may play in Dolby Atmos");
  atmos = false;  // it plays in stereo: Dolby Atmos is off here
  await looks(context, 4);
  assert.equal(stored.atmosPlays, false);
  assert.equal(sent.length, 1, "decided again with what was learnt");
  const later = follower({ state, schedule: (plan) => (sent.push(plan), { ok: true }), http: catalog, stored });
  await looks(later, 3);
  assert.equal(sent.length, 2, "known from the start the next time");
});

test("a next song with a Dolby Atmos version is decided again once Apple's player has loaded it", async () => {
  const sent = [];
  let atmos;  // Apple's player has not loaded the next song yet
  // Only the next song has a Dolby Atmos version, and nothing was learnt here yet.
  const traits = (url) => (url.includes("/songs/2?") ? ["atmos"] : []);
  const catalog = async (url) => ({ status: 200, text: JSON.stringify({ data: [{ attributes: { audioTraits: traits(url) } }] }) });
  const state = () => ({ ...queue(160), next: { ...queue(160).next, atmos } });
  const context = follower({ state, schedule: (plan) => (sent.push(plan), { ok: true }), http: catalog });
  await looks(context, 3);
  assert.equal(sent.length, 0, "it may well play in Dolby Atmos");
  atmos = false;  // loaded, in stereo: Dolby Atmos does not play here
  await looks(context, 3);
  assert.equal(sent.length, 1, "mixed into after all");
  atmos = undefined;  // reloaded a moment later: what was known still holds
  await looks(context, 3);
  assert.equal(sent.length, 1, "not decided again");
});

test("songs with a Dolby Atmos version are asked for in stereo only with the setting and AutoMix on", async () => {
  const asked = [];
  const logs = [];
  const preferStereo = (want) => asked.push(want);
  const context = follower({ state: () => queue(100), schedule: () => ({ ok: true }), preferStereo, logs });
  await looks(context, 1);
  context.settings.stereo = true;
  await looks(context, 2);
  context.settings.style = "Off";
  await looks(context, 1);
  assert.deepEqual(asked, [false, true, true, false], "at every look: the kernel acts on a stereo song once one plays");
  assert.deepEqual(logs.filter((text) => /stereo|Dolby Atmos left/.test(text)), [
    "Songs with a Dolby Atmos version are asked for in stereo, to mix them",
    "Dolby Atmos left to Apple Music's choice",
  ]);
});

test("nothing is learnt of Dolby Atmos while the songs are asked for in stereo", async () => {
  const stored = {};
  const catalog = async () => ({ status: 200, text: JSON.stringify({ data: [{ attributes: { audioTraits: ["atmos"] } }] }) });
  const state = () => ({ ...queue(160), current: { ...queue(160).current, atmos: false } });
  const context = follower({ state, schedule: () => ({ ok: true }), http: catalog, stored, preferStereo() {},
    config: { stereo: true } });
  await looks(context, 4);
  assert.equal(stored.atmosPlays, undefined, "in stereo because it was asked for, not because Dolby Atmos is off");
});

test("an Ampify without preferStereo leaves Dolby Atmos alone and still mixes", async () => {
  const sent = [];
  const context = follower({ state: () => queue(160), schedule: (plan) => (sent.push(plan), { ok: true }) });
  await looks(context, 3);
  assert.equal(sent.length, 1);
});

test("crossfade only and off are honoured", () => {
  const a = song();
  const b = song({ attributes: { albumName: "Other" } });
  assert.equal(planMix(a, b, { ...OPTIONS, style: "Crossfade only" }).kind, "crossfade");
  assert.equal(planMix(a, b, { ...OPTIONS, style: "Off" }).kind, "none");
});

// ---- with a kernel that can cut, filter, echo and loop (Ampify.automix.state().features)

const CAN = { ...OPTIONS, can: new Set(["cut", "filter", "echo", "loop"]) };

// Check of src/core/automix/mix_plan.cpp, cuts, filters, echoes and loops included.
function assertKernelTakes(plan, a, b) {
  const keys = plan.keys;
  const [first, last] = [keys[0], keys.at(-1)];
  assert.ok(keys.length >= 2 && keys.length <= 64);
  for (let i = 1; i < keys.length; i++) assert.ok(keys[i][0] >= keys[i - 1][0], "keys in time order");
  for (const key of keys) {
    assert.ok([3, 5, 7, 9].includes(key.length), `a key of ${key.length} numbers`);
    for (const value of key.slice(1)) assert.ok(value >= 0 && value <= 1, "volumes, lows and filters within 0..1");
  }
  assert.deepEqual([first[1], first[2]], [1, 0]);
  assert.deepEqual([last[1], last[2]], [0, 1]);
  assert.equal(last[4] ?? 1, 1, "B has its lows at the end");
  assert.equal(last[6] ?? 0, 0, "and is no longer filtered");
  assert.equal(last[8] ?? 0, 0, "from below either");
  const cut = keys.length === 2 && first[0] === last[0];
  const rate = plan.rate ?? 1;
  if (cut) {
    assert.ok(rate === 1 && !plan.echo && !plan.loop, "a cut has no deck");
    assert.ok(first[0] < a.duration);
  } else {
    assert.ok(last[0] > first[0] && last[0] - first[0] <= 60);
  }
  const room = roomAfter(rate);
  if (plan.loop) {
    assert.ok(a.duration - first[0] >= room, "the mix starts with the kernel's room after it");
    assert.ok(plan.loop.from >= first[0] && plan.loop.from < last[0], "the loop starts within the mix");
    assert.ok(plan.loop.length >= 0.2 && plan.loop.length <= 8);
    assert.ok(plan.loop.from + plan.loop.length + 1 <= a.duration, "and ends a second before the song does");
    let [at, length] = [plan.loop.from, plan.loop.length];
    for (const [rollAt, rollLength] of plan.loop.rolls ?? []) {
      assert.ok(rollLength >= 0.03 && rollLength < length, "each roll shorter than the one before");
      const turns = (rollAt - at) / length;
      assert.ok(turns >= 0.998 && Math.abs(turns - Math.round(turns)) * length <= 0.002, "on a turn of the one before");
      assert.ok(rollAt < last[0], "within the mix");
      [at, length] = [rollAt, rollLength];
    }
  } else if (!cut) {
    assert.ok(a.duration - last[0] >= room, "the song goes on after the mix");
  }
  if (plan.echo) {
    const { from, to, delay, feedback, level = 0.7 } = plan.echo;
    assert.ok(from >= first[0] && from < to && to <= last[0], "the echo is thrown within the mix");
    assert.ok(delay >= 0.05 && delay <= 2 && feedback >= 0 && feedback <= 0.9);
    assert.ok(level > 0 && level <= 2, "an echo level the kernel takes");
  }
  if (plan.glideTo !== undefined) {
    assert.ok(rate >= 0.7 && rate <= 1.4 && plan.glideTo > first[0] && plan.glideTo <= last[0]);
    assert.ok(!plan.loop && !plan.gate && plan.rateFrom === undefined);
  } else {
    assert.ok(rate >= 0.9 && rate <= 1.1, "a speed the current song alone may take");
  }
  for (const [name, points] of Object.entries(plan.curves ?? {})) {
    const volume = /volume/i.test(name);
    points.forEach(([time, value, power = 1], i) => {
      assert.ok(time >= first[0] && time <= last[0] && (i === 0 || time > points[i - 1][0]), `${name} in time order, within the mix`);
      assert.ok(volume ? value >= 0 && value <= 1 : value >= 10 && value <= 20000);
      assert.ok(Math.abs(power) >= 0.1 && Math.abs(power) <= 10);
    });
    const ends = { volume: 0, nextVolume: 1, nextLowPass: 20000, nextHighPass: 10 };
    if (name in ends) assert.equal(points.at(-1)[1], ends[name], `${name} at its end`);
  }
  if (plan.reverb) {
    const { from, to, send } = plan.reverb;
    assert.ok(!cut && from >= first[0] && from < to && to <= last[0] && send > 0 && send <= 1, "a reverb the kernel takes");
  }
  if (plan.gate) {
    const { beats, on, duck, until } = plan.gate;
    assert.ok(beats.length >= 1 && beats.length <= 128, "stabs the kernel takes");
    for (let i = 1; i < beats.length; i++) assert.ok(beats[i] > beats[i - 1], "stabs in time order");
    assert.ok(beats[0] >= first[0] && beats.at(-1) < last[0], "stabs within the mix");
    assert.ok(on >= 0.02 && on <= 2 && duck >= 0 && duck <= 1);
    assert.ok(until > beats[0] && until <= last[0], "the gate ends within the mix");
  }
  assert.ok(plan.bStart >= 0 && plan.bStart + (last[0] - first[0]) / rate < b.duration);
}

// Heard on 24/11 (fondu-2): a song fading out, then one whose drop comes after seven quiet seconds: four seconds of
// near silence between them.
test("a crossfade into a quiet intro lands the next song's drop where the current song has faded out", () => {
  const a = song({ fadeOut: { startInMilliseconds: 190000, endInMilliseconds: 198000 },
                   level: (t) => (t < 190 ? -8 : t < 193 ? -14 : t < 198 ? -24 : -60) });
  const b = song({ bpm: 138, firstBeat: 2.5, level: (t) => (t < 9 ? -24 : -8), attributes: { albumName: "Other" } });
  const result = planMix(a, b, { ...CAN, style: "Crossfade only" });
  assert.equal(result.kind, "crossfade");
  assertKernelTakes(result.plan, a, b);
  const { keys, bStart } = result.plan;
  const dropAt = keys[0][0] + (9 - bStart);
  assert.ok(Math.abs(dropAt - 193) < 0.6, `the drop lands where the current song falls away (${dropAt})`);
  // The current song's own fade is 6 dB down before the drop; the next song's intro started at once left 16 dB.
  const hole = deepestHole(a, b, result.plan);
  const before = deepestHole(a, b, { ...result.plan, bStart: 0 });
  assert.ok(hole < 8 && before > 12, `no hole between them (${hole.toFixed(1)} dB, ${before.toFixed(1)} before)`);
});

test("a song that fades out by itself keeps its crossfade, filtered", () => {
  const a = song({ fadeOut: { startInMilliseconds: 190000, endInMilliseconds: 198000 } });
  const b = song({ bpm: 138, firstBeat: 2.5, attributes: { albumName: "Other" } });
  const result = planMix(a, b, { ...CAN, style: "Crossfade only" });
  assert.equal(result.kind, "crossfade");
  assertKernelTakes(result.plan, a, b);
  assert.deepEqual(Array.from(result.plan.keys, (key) => Array.from(key)),
                   [[189, 1, 0, 1, 1, 0, 0.4], [190, 1, 0.7, 1, 1, 0.2, 0], [198, 0, 1, 1, 1, 0.4, 0]]);
});

test("a crossfade never lasts longer than twelve seconds, whatever an older AutoMix let the setting be", () => {
  // A fade-out of 28 seconds, heard to its end.
  const a = song({ fadeOut: { startInMilliseconds: 170000, endInMilliseconds: 198000 } });
  const b = song({ attributes: { albumName: "Other" } });
  for (const maxSeconds of [12, 20, 30]) {
    const { kind, plan } = planMix(a, b, { ...CAN, style: "Crossfade only", maxSeconds });
    assert.equal(kind, "crossfade");
    assert.ok(plan.keys.at(-1)[0] - plan.keys[0][0] <= 12 + 1e-9, `${maxSeconds}: ${JSON.stringify(plan.keys)}`);
  }
});

test("a kernel that turns voices down has the current singer go down over the first third of a crossfade", () => {
  const fades = { ...CAN, style: "Crossfade only" };
  const voice = { ...fades, can: new Set([...CAN.can, "voice-out"]) };
  const b = song({ attributes: { albumName: "Other" } });
  const sung = song({ vocals: [[20, 199]] });
  const { kind, plan } = planMix(sung, b, voice);
  assert.equal(kind, "crossfade");
  const [first, last] = [plan.keys[0][0], plan.keys.at(-1)[0]];
  assert.equal(plan.voiceOut.from, first);
  assert.ok(Math.abs(plan.voiceOut.to - (first + (last - first) / 3)) < 1e-9);
  assert.equal(plan.voiceOut.keep, 0.3);
  // Nothing to turn down: no singer there, an older kernel, a song in Dolby Atmos, or one of Apple's own mixes.
  assert.equal(planMix(song(), b, voice).plan.voiceOut, undefined);
  assert.equal(planMix(sung, b, fades).plan.voiceOut, undefined);
  const atmos = { ...voice, can: new Set([...voice.can, "atmos"]) };
  assert.equal(planMix({ ...sung, atmos: true }, b, atmos).plan?.voiceOut, undefined);
  const apples = planMix(sung, b, { ...voice, style: "Auto" });
  assert.notEqual(apples.kind, "crossfade");
  assert.equal(apples.plan.voiceOut, undefined);
});

const STYLED = { ...OPTIONS, can: new Set(["cut", "filter", "echo", "loop", "crossover", "gate", "roll"]) };
test("a crossfade after a fade already deep where it starts lands the next song's drop there, not past it", () => {
  // Down 9 dB within two seconds, then slowly on to near silence at 195 s: deep already where a 12 s crossfade starts.
  const level = (t) => (t < 170 ? -8 : t < 172 ? -8 - (t - 170) * 4.5 : t < 195 ? -17 - (t - 172) * 8 / 23 : -60);
  const a = song({ level, fadeOut: { startInMilliseconds: 170000, endInMilliseconds: 195000 } });
  const b = song({ bpm: 96, level: (t) => (t < 7 ? -25 : -8), attributes: { albumName: "Other" } });
  const result = planMix(a, b, { ...CAN, style: "Crossfade only" });
  assert.equal(result.kind, "crossfade");
  assertKernelTakes(result.plan, a, b);
  assert.ok(Math.abs(result.plan.bStart - 7) < 1e-6, `its drop at the crossfade's start (${result.plan.bStart})`);
});

// ---- Auto: as the planner of macOS 27 answers

const APPLE = STYLED;

test("like Apple, a song rings until it is under -30 dB for good, the next one in full from its first sound over it", () => {
  // Down 4 dB a second from 186 s; a last note at 192 s brings it back over -30 dB once.
  const a = song({ duration: 200, level: (t) => (t < 186 ? -10 : t === 192 ? -29 : -10 - 4 * (t - 186)) });
  const b = song({ duration: 200, bpm: 90, loudFrom: 1.5 });
  const result = planMix(a, b, APPLE);
  assert.equal(result.kind, "ring");
  assertKernelTakes(result.plan, a, b);
  const { keys, bStart } = result.plan;
  assert.equal(keys[0][0], 192.5);
  assert.equal(bStart, 1.5);
  assert.ok(keys[1][0] - keys[0][0] < 0.05 && keys[1][1] === 1 && keys[1][2] === 1, "in full at once, over the ring");
  assert.deepEqual([keys[2][1], keys[2][2]], [1, 1], "which stays whole to its very end");
  assert.equal(result.plan.voiceOut, undefined);
});

test("like Apple, a ring longer than ten seconds is joined ten seconds before its end", () => {
  const a = song({ duration: 200, level: (t) => (t < 170 ? -10 : -35) });
  const result = planMix(a, song({ duration: 200, bpm: 90 }), APPLE);
  assertKernelTakes(result.plan, a, song({ duration: 200 }));
  assert.equal(result.plan.keys[0][0], 190);
});

test("like Apple, the next song starts from its first quiet sound, not from its silence", () => {
  const a = song({ duration: 200, level: (t) => (t < 186 ? -10 : -40) });
  const b = song({ duration: 200, bpm: 90, level: (t) => (t < 1 ? -70 : t < 6 ? -49 : -10) });
  assert.equal(planMix(a, b, APPLE).plan.bStart, 1);
});

test("like Apple, a loudness curve longer than the song leaves a plain crossfade of its last two seconds", () => {
  const a = { ...song({ duration: 204, level: (t) => (t < 186 ? -10 : -40) }), duration: 200 };
  const { plan } = planMix(a, song({ duration: 200, bpm: 90, loudFrom: 1.5 }), APPLE);
  assertKernelTakes(plan, a, song({ duration: 200 }));
  assert.deepEqual([plan.keys[0][0], plan.bStart, plan.keys.length], [198, 0, 2]);
});

test("like Apple, a song loud to its end is not cut short", () => {
  const [a, b] = [song({ duration: 200, bpm: 120 }), song({ duration: 200, bpm: 90 })];
  const result = planMix(a, b, APPLE);
  assertKernelTakes(result.plan, a, b);
  assert.ok(result.plan.keys[0][0] > 198);
});

test("like Apple, two songs that could share a beat are joined by the ring too, not by a mix Apple would not make", () => {
  const [a, b] = [song({ bpm: 124 }), song({ bpm: 125, attributes: { albumName: "Other" } })];
  assert.equal(planMix(a, b, APPLE).kind, "ring");
});

// A song of these genres, as the catalog gives them: the first is its main one, each with the genre it belongs to.
const GENRES = { Pop: ["14", "34"], Dance: ["17", "34"], House: ["1048", "17"], Rap: ["18", "34"], Soul: ["15", "34"], Rock: ["21", "34"],
  Metal: ["1153", "21"], Electronic: ["7", "34"], Classical: ["5", "34"], Jazz: ["11", "34"], "K-Pop": ["51", "14"], Anime: ["29", "34"], Oldies: ["1293", "14"],
  Christian: ["22", "34"], "Christian Pop": ["1096", "22"], Music: ["34", undefined] };
const genred = (names, given = {}) => ({ ...given, attributes: { ...given.attributes,
  genres: [...[names].flat(), ...([names].flat().includes("Music") ? [] : ["Music"])].map((name) => GENRES[name]) } });

// A song at 120 bpm (a bar every 2 s) whose sections start on the bars `sections`.
const sectioned = (sections, given) => {
  const made = song({ bpm: 120, duration: 200, attributes: genred("Pop").attributes, ...given });
  const times = Array.from({ length: 398 }, (_, i) => i / 2);
  const score = times.map((_, i) => (i % 4 ? 200 : sections.includes(i / 4) ? 899 : 400));
  return { ...made, structure: { videoEvents: { timeInSeconds: times, score } } };
};
const FALLING = { level: (t) => (t < 186 ? -8 : -8 - 4 * (t - 186)) };
const OPENING = { level: (t) => (t < 8 ? -25 : -8) };

test("like Apple, a last section that only falls plays whole over the bars before the next song's first section", () => {
  const [a, b] = [sectioned([0, 40, 92], FALLING), sectioned([4, 20, 40], OPENING)];
  const result = planMix(a, b, APPLE);
  assert.equal(result.kind, "smart");
  assertKernelTakes(result.plan, a, b);
  const { keys, bStart } = result.plan;
  assert.ok(Math.abs(keys[0][0] - 186) <= 0.5, `from where it falls: ${keys[0][0]}`);
  assert.equal(bStart, 4, "two bars before the section at 8 s");
  assert.ok(keys.at(-2)[0] > 199 && keys.at(-2)[1] === 1, "whole to its very end");
  const full = keys.find((key) => key[2] === 1);
  assert.ok(Math.abs(full[0] - keys[0][0] - 2) < 0.01, "a quiet intro comes in over two seconds");
});

test("like Apple, a last section longer than the kernel's longest mix is left to ring instead", () => {
  const long = sectioned([0, 32, 68], { level: (t) => (t < 136 ? -8 : Math.max(-70, -8 - 1.05 * (t - 136))) });
  const b = sectioned([4, 20, 40], OPENING);
  const { kind, plan } = planMix(long, b, APPLE);
  assert.equal(kind, "ring");
  assertKernelTakes(plan, long, b);
});

test("like Apple, a last section soon silent goes into a reverb, with a kernel that has it", () => {
  const reverb = { ...APPLE, can: new Set([...APPLE.can, "reverb"]) };
  const b = sectioned([4, 20, 40], OPENING);
  const soon = (silent) => sectioned([0, 40, 92], { level: (t) => (t < 184 ? -8 : t < silent ? -8 - 4 * (t - 184) : -70) });
  const { plan } = planMix(soon(188), b, reverb);
  assertKernelTakes(plan, soon(188), b);
  const at = plan.keys[0][0];
  assert.deepEqual({ ...plan.reverb }, { from: at, to: at + 2, send: 0.75 });
  assert.equal(planMix(soon(188), b, APPLE).plan.reverb, undefined, "a kernel without it");
  assert.equal(planMix(soon(190), b, reverb).plan.reverb, undefined, "five seconds of sound are enough");
  const atmos = { ...reverb, can: new Set([...reverb.can, "atmos"]), atmosPlays: true };
  assert.equal(planMix({ ...soon(188), atmos: true }, b, atmos).plan?.reverb, undefined, "stereo only");
});

test("like Apple, an ending that grows again, however little, is left to ring instead", () => {
  const b = sectioned([4, 20, 40], OPENING);
  const again = { level: (t) => FALLING.level(t) + (t >= 190 && t < 190.5 ? 3 : 0) };
  assert.equal(planMix(sectioned([0, 40, 92], again), b, APPLE).kind, "ring");
});

test("like Apple, neither a next song as loud from the start nor jazz is mixed by the section", () => {
  const a = sectioned([0, 40, 92], FALLING);
  assert.equal(planMix(a, sectioned([4, 20, 40], { level: () => -8 }), APPLE).kind, "ring");
  assert.equal(planMix(a, sectioned([4, 20, 40], genred(["Jazz", "Electronic"], OPENING)), APPLE).kind, "ring");
});

// The second player's Dolby Atmos stream ends with the song, two seconds ahead of what is heard.
test("a mix out of Dolby Atmos is over two seconds before the song, whatever the style", () => {
  const next = [sectioned([4, 20, 40], OPENING), song({ bpm: 120, attributes: { albumName: "Other" } })];
  const current = [sectioned([0, 40, 92], FALLING), song({ bpm: 120 }), song({ loudTo: 195 })];
  const kinds = new Set();
  for (const style of ["Auto", "Crossfade only"]) {
    for (const song of current) for (const b of next) {
      const { kind, plan } = planMix({ ...song, atmos: true }, b, { ...GLIDE, style, can: new Set([...GLIDE.can, "atmos"]) });
      kinds.add(kind);
      assert.ok(song.duration - plan.keys.at(-1)[0] >= 2.1, `${style}, ${kind}: ends at ${plan.keys.at(-1)[0]}`);
    }
  }
  assert.deepEqual([...kinds].sort(), ["crossfade", "ring", "smart"]);
});

// The same with a bar every `bar` seconds.
const paced = (bar, sections, given = {}) => {
  const made = sectioned(sections, given);
  const times = Array.from({ length: Math.floor(796 / bar) }, (_, i) => i * bar / 4).filter((t) => t < 199);
  const score = times.map((_, i) => (i % 4 ? 200 : sections.includes(i / 4) ? 899 : 400));
  return { ...made, structure: { videoEvents: { timeInSeconds: times, score } } };
};
const GLIDE = { ...APPLE, can: new Set([...APPLE.can, "reverb", "curves", "glide"]) };
const RISING = { level: (t) => (t < 32 ? -16 : -8) };

test("like Apple, two songs that dance are brought to one tempo over eight bars, the next one's drop at their end", () => {
  const [a, b] = [paced(2, [0, 40, 92]), paced(1.8, [0, 8, 16, 24], { level: (t) => (t < 28.8 ? -16 : -8) })];
  const { kind, bars, plan } = planMix(a, b, GLIDE);
  assert.equal(kind, "glide");
  assert.equal(bars, 8);
  assertKernelTakes(plan, a, b);
  const [from, to] = [plan.keys[0][0], plan.keys[1][0]];
  assert.ok(Math.abs(to - from - 16) < 1e-9 && to > 190, "the last eight bars there is room for");
  assert.equal(plan.glideTo, to);
  assert.ok(Math.abs(plan.rate - 2 / 1.8) < 1e-9);
  assert.ok(Math.abs(plan.bStart - 14.4) < 1e-9, "the eight bars before it grows the most");
  assert.equal(JSON.stringify(plan.curves.lowPass), JSON.stringify([[from, 20000, -2], [to, 200]]));
  assert.equal(planMix(a, b, APPLE).kind === "glide", false, "a kernel that cannot");
  const atmos = { ...GLIDE, can: new Set([...GLIDE.can, "atmos"]), atmosPlays: true };
  assert.notEqual(planMix(a, { ...b, atmos: true }, atmos).kind, "glide");
});

test("like Apple, tempos further apart take sixteen bars, and those too far apart no beat at all", () => {
  const a = paced(2, [0, 40, 92]);
  const { bars, plan } = planMix(a, paced(1.6, [0, 8, 16, 24], RISING), GLIDE);
  assert.equal(bars, 16);
  assertKernelTakes(plan, a, paced(1.6, [0, 8, 16, 24], RISING));
  const [from, to] = [plan.keys[0][0], plan.keys[1][0]];
  assert.ok(Math.abs(plan.curves.volume.at(-1)[0] - (from + (to - from) * 0.75)) < 1e-9, "handed over at three quarters");
  assert.notEqual(planMix(a, paced(1.45, [0, 8, 16, 24], RISING), GLIDE).kind, "glide");
});

test("like Apple, a song that changes its tempo is matched by the part that is mixed", () => {
  // Bars of 1.3 s for 40 bars, then of 2 s: only its end is near enough to the next song.
  const a = paced(2, [0, 40, 92]), times = Array.from({ length: 440 }, (_, i) => (i < 160 ? i * 0.325 : 52 + (i - 160) * 0.5)).filter((t) => t < 199);
  a.structure = { videoEvents: { timeInSeconds: times, score: times.map((_, i) => (i % 4 ? 200 : [0, 160, 368].includes(i) ? 899 : 400)) } };
  const b = paced(1.8, [0, 8, 16, 24], { level: (t) => (t < 28.8 ? -16 : -8) });
  const { style, plan } = planMix(a, b, GLIDE);
  assert.equal(style, "filters");
  assertKernelTakes(plan, a, b);
  assert.ok(Math.abs(plan.rate - 2 / 1.8) < 1e-9);
  assert.notEqual(planMix(paced(1.3, [0, 40, 92]), b, GLIDE).kind, "glide", "at one tempo, 1.3 s to 1.8 s is too far");
});

test("like Apple, a song in three is not laid on one in four", () => {
  const waltz = paced(2, [0, 40, 92]);
  const times = Array.from({ length: 390 }, (_, i) => i / 2);
  waltz.structure = { videoEvents: { timeInSeconds: times, score: times.map((_, i) => (i % 3 ? 200 : i % 96 ? 400 : 899)) } };
  assert.notEqual(planMix(waltz, paced(1.6, [0, 8, 16, 24], RISING), GLIDE).kind, "glide");
});

test("like Apple, slow songs whose sixteen bars pass the kernel's minute are mixed another way", () => {
  const [a, b] = [paced(3.9, [0, 8, 16, 24]), paced(3, [0, 8, 16], { level: (t) => (t < 48 ? -16 : -8) })];
  const { kind, plan } = planMix(a, b, GLIDE);
  assert.notEqual(kind, "glide");
  assertKernelTakes(plan, a, b);
});

test("like Apple, half a tempo is the same beat", () => {
  const [a, b] = [paced(1.5, [0, 40, 92]), paced(3, [0, 4, 8, 12], RISING)];
  const { kind, plan } = planMix(a, b, GLIDE);
  assert.equal(kind, "glide");
  assertKernelTakes(plan, a, b);
  assert.ok(Math.abs(plan.rate - 1) < 1e-9);
});

test("like Apple, songs that do not dance, acoustic ones and some genres are not mixed on the beat", () => {
  const b = paced(1.8, [0, 8, 16, 24], RISING);
  const rated = (name, value) => { const song = paced(2, [0, 40, 92]); return { ...song, analysis: { ...song.analysis, [name]: { main: value } } }; };
  assert.equal(planMix(rated("danceability", 0.3), b, GLIDE).kind, "glide");
  assert.notEqual(planMix(rated("danceability", 0.25), b, GLIDE).kind, "glide");
  assert.equal(planMix(rated("acousticness", 0.84), b, GLIDE).kind, "glide");
  assert.notEqual(planMix(rated("acousticness", 0.85), b, GLIDE).kind, "glide");
  const of = (...genres) => planMix(paced(2, [0, 40, 92], genred(genres)), b, GLIDE).kind;
  for (const genres of [["Rock"], ["Rock", "Pop"], ["Metal", "Music", "Rock"], ["Classical", "Dance"], ["Oldies", "Pop"], ["Music"], ["Music", "Rock", "Classical"]]) assert.notEqual(of(...genres), "glide", genres);
  for (const genres of [["K-Pop", "Music", "Pop"], ["Electronic"], ["Dance", "Rock"], ["House", "Dance"], ["Music", "Dance"], ["Music", "Rock", "Pop"], ["Pop", "Oldies"],
    ["Christian", "Christian Pop"], ["Music", "Jazz", "Pop"]]) {
    assert.equal(of(...genres), "glide", genres);
  }
  assert.notEqual(of("House"), "glide", "Apple knows no genre of a song when one lacks the genre above it");
});

test("like Apple, J-Pop is mixed where the catalog leaves its id out", () => {
  const b = paced(1.8, [0, 8, 16, 24], RISING);
  const named = (name) => paced(2, [0, 40, 92], { attributes: { genreNames: [name, "Music"], genres: [["34", undefined]] } });
  assert.equal(planMix(named("J-pop"), b, GLIDE).kind, "glide");
  assert.notEqual(planMix(named("Enka"), b, GLIDE).kind, "glide");
});

test("like Apple, phrases are counted from the first two sections that are whole phrases apart", () => {
  const b = sectioned([0, 10, 17, 25], { level: (t) => (t < 34 ? -25 : -8) });
  const { plan } = planMix(sectioned([0, 40, 92], FALLING), b, GLIDE);
  assert.equal(plan.bStart % 8, 2, `on the phrases of the bars 1, 9, 17: ${plan.bStart}`);
});

// The same with single beats or bars longer: `late` is [beat, seconds] pairs.
const shaken = (made, late) => {
  const { timeInSeconds, score } = made.structure.videoEvents;
  const times = timeInSeconds.map((time, i) => time + late.reduce((sum, [beat, by]) => sum + (i > beat ? by : 0), 0));
  return { ...made, structure: { videoEvents: { timeInSeconds: times, score } } };
};

test("like Apple, a beat out of place keeps the phrases after it out of a mix, one only a little off does not", () => {
  const a = paced(2, [0, 40, 92]);
  const b = (by) => shaken(paced(1.8, [0, 8, 16, 24], RISING), [[18, by]]);
  const best = planMix(a, b(0), GLIDE).plan.bStart;
  assert.ok(Math.abs(planMix(a, b(0.03), GLIDE).plan.bStart - best) < 0.031);
  const held = shaken(paced(1.8, [0, 8, 16, 24], RISING), [[42, 0.04]]);
  assert.notEqual(planMix(a, held, GLIDE).plan.bStart, best, "a beat 40 ms late in the sixteen bars before that drop");
});

test("like Apple, a bar off the song's tempo cuts the bars before it from the mix", () => {
  const slow = [0, 1, 2, 3].map((beat) => [90 * 4 + beat, 0.012]);
  const { plan } = planMix(shaken(paced(2, [0, 40, 92]), slow), paced(1.8, [0, 8, 16, 24], RISING), GLIDE);
  assert.ok(plan.keys[1][0] <= 176.1, `it ends before the bars too few after that one: ${plan.keys[1][0]}`);
});

test("like Apple, a song that fades faster than 1 dB a second does not go in its last phrases", () => {
  const b = paced(1.8, [0, 8, 16, 24], RISING);
  const fading = (by) => paced(2, [0, 40, 92], { level: (t) => (t < 160 ? -8 : -8 - by * (t - 160)) });
  assert.ok(planMix(fading(0.6), b, GLIDE).plan.keys[1][0] > 190);
  assert.ok(planMix(fading(1.5), b, GLIDE).plan.keys[1][0] < 185);
});

const BEATS = { ...GLIDE, can: new Set([...GLIDE.can, "echo-fade", "remix"]) };
const POP_ONLY = { ...GLIDE, can: new Set([...GLIDE.can, "echo-fade"]) };
const mixedAs = (style, a, b, options = BEATS) => planMix(a, b, { ...options, prefer: style });

test("like Apple, of two pop songs the first breaks off into an echo and the next comes in on its drop", () => {
  const [a, b] = [paced(2, [0, 40, 92]), paced(1.8, [0, 8, 16, 24], { level: (t) => (t < 14.4 ? -16 : -8) })];
  const { style, plan } = mixedAs("echo", a, b);
  assert.equal(style, "echo");
  assertKernelTakes(plan, a, b);
  const [from, to] = [plan.keys[0][0], plan.keys[1][0]];
  assert.ok(Math.abs(to - from - 4) < 1e-9 && from % 8 === 0, `two bars from the start of a phrase: ${from} to ${to}`);
  assert.ok(Math.abs(plan.bStart + (to - from) / plan.rate - 14.4) < 1e-9, "the drop at their end");
  assert.equal(plan.glideTo, to);
  about(plan.echo.delay, 0.5 / (1 + (plan.rate - 1) * 0.75), "the beat as it is heard while it rings");
  assert.deepEqual({ ...plan.echo, delay: 0, fade: [...plan.echo.fade] },
    { from, to: from + 2, delay: 0, feedback: 0.6, level: 0.5, lowPass: 3500, rises: true, fade: [from + 3, to] });
  assert.equal(plan.curves.volume.at(-1)[0], from + 2, "broken off after a bar");
  assert.equal(planMix(a, b, GLIDE).style, "filters", "a kernel whose echo cannot fade");
});

// Where a style puts the current song's end, its last bars, and the next song's drop.
const ends = ({ plan }, whole = 1) => {
  const [from, to] = [plan.keys[0][0], plan.keys[1][0]];
  return { from, to: from + (to - from) / whole, drop: plan.bStart + (to - from) / whole / plan.rate };
};
const about = (x, y, what) => assert.ok(Math.abs(x - y) < 1e-6, `${what}: ${x}, not ${y}`);
const RISE_AT = (at) => ({ level: (t) => (t < at ? -16 : -8) });

test("like Apple, a pop song may go away in a reverb instead, two bars past its phrase", () => {
  const [a, b] = [paced(2, [0, 40, 92]), paced(1.8, [0, 8, 16, 24], RISE_AT(14.4))];
  const mix = mixedAs("reverb", a, b);
  assert.equal(mix.style, "reverb");
  assertKernelTakes(mix.plan, a, b);
  const { from, to, drop } = ends(mix);
  about(to - from, 8, "four bars");
  assert.equal(to % 8, 4, "two bars after a phrase");
  about(drop, 14.4 + 1.8, "a bar after the drop");
  const { tempo, current, next } = mix.plan.remix;
  assert.equal(tempo, 120);
  about(current.reverb.from, from + 2.5, "the reverb");
  assert.equal(current.filters.length, 2);
  assert.equal(next.filters[0].type, "high");
  assert.equal(mixedAs("reverb", a, b, POP_ONLY).style, "echo", "a kernel without effects");
});

test("like Apple, rap breaks off into its last beats or goes round on them", () => {
  const [a, b] = [paced(2, [0, 40, 92], genred("Rap")), paced(1.8, [0, 8, 16, 24], genred("Soul", RISE_AT(14.4)))];
  const echo = mixedAs("rap echo", a, b), round = mixedAs("repeater", a, b);
  assert.equal(echo.style, "rap echo");
  assert.equal(round.style, "repeater");
  for (const mix of [echo, round]) assertKernelTakes(mix.plan, a, b);
  const { from, to } = ends(echo);
  assert.equal(to % 8, 2, "a bar after a phrase");
  about(ends(echo).drop, 14.4 + 1.8, "a bar after the drop");
  about(echo.plan.glideTo, from + 6, "one tempo from three quarters on");
  const slowed = (rate) => 1 + (rate - 1) * 11 / 12;
  about(echo.plan.echo.delay, 0.5 / slowed(echo.plan.rate), "a beat at 120, as it is heard while it rings");
  about(echo.plan.curves.volume.at(-1)[0], from + 4.1, "broken off half way");
  assert.equal(ends(round).to % 8, 0, "at a phrase");
  about(ends(round).drop, 14.4, "at the drop");
  assert.deepEqual([...round.plan.remix.current.repeater.beats[0]], [ends(round).from + 4, 2]);
  const fast = paced(1.9, [0, 40, 92], genred("Rap"));
  const quick = mixedAs("rap echo", fast, b).plan;
  about(quick.echo.delay, 0.95 / slowed(quick.rate), "two beats of a faster song");
  assert.equal(mixedAs("repeater", a, paced(1.8, [0, 8, 16, 24], RISE_AT(14.4))).style === "repeater", false, "both songs must be rap or soul");
});

test("like Apple, two dance songs are chopped into each other, or rolled in when they share a key", () => {
  const inKey = (made, tonic) => ({ ...made, analysis: { ...made.analysis, key: { main: { tonic, mode: "minor" } }, melodicness: { main: 0.8 } } });
  const a = inKey(paced(2, [0, 40, 92], genred(["House", "Dance"])), "A");
  const b = (tonic) => inKey(paced(1.8, [0, 8, 16, 24], genred("Dance", RISE_AT(43.2))), tonic);
  const gate = mixedAs("repeater and gate", a, b("A")), roll = mixedAs("roll", a, b("A"));
  assert.equal(gate.style, "repeater and gate");
  assert.equal(roll.style, "roll");
  for (const mix of [gate, roll]) assertKernelTakes(mix.plan, a, b("A"));
  assert.equal(gate.bars, 8);
  assert.equal(roll.bars, 18);
  about(ends(roll).drop, 43.2 + 3.6, "two bars after the drop");
  assert.equal((ends(roll).to - 4) % 8, 0, "and after a phrase");
  assert.deepEqual(Array.from(roll.plan.remix.current.repeater.beats, (piece) => piece[1]), [4, 2, 1, 0.5, 0.25]);
  assert.notEqual(mixedAs("roll", a, b("E")).style, "roll", "a fifth apart is not the same key");
  assert.equal(mixedAs("filters apart", a, b("E")).style, "filters apart", "but close enough for the filters");
  assert.notEqual(mixedAs("filters apart", a, b("Bb")).style, "filters apart");
});

test("like Apple, two singers at once keep the filters from being set apart", () => {
  const a = paced(2, [0, 40, 92]), b = paced(1.8, [0, 8, 16, 24], genred("Anime", RISE_AT(28.8)));
  const sings = (made, from, to, strength = "low") => ({ ...made, analysis: { ...made.analysis, melodicness: { main: 0.1 },
    vocalActivity: [{ startInMilliseconds: from * 1000, endInMilliseconds: to * 1000, strength }] } });
  assert.equal(mixedAs("filters apart", sings(a, 0, 1), b).style, "filters apart");
  const under = (from, to, strength) => mixedAs("filters apart", sings(a, 0, 199), sings(b, from, to, strength)).style;
  assert.equal(under(0, 60, "very-low"), "filters apart", "hardly a voice");
  assert.notEqual(under(0, 60), "filters apart");
});

test("like Apple, a pair is drawn one of the styles that suit it, by their scores, and keeps it", () => {
  const drop = RISE_AT(14.4), counts = {};
  for (let i = 0; i < 400; i++) {
    const [a, b] = [{ ...paced(2, [0, 40, 92]), id: `a${i}` }, { ...paced(1.8, [0, 8, 16, 24], drop), id: `b${i}` }];
    const { style } = planMix(a, b, BEATS);
    counts[style] = (counts[style] ?? 0) + 1;
    if (i < 5) assert.equal(planMix(a, b, BEATS).style, style);
  }
  assert.deepEqual(Object.keys(counts).sort(), ["echo", "reverb"]);
  assert.ok(Math.abs(counts.echo - 200) < 40, `as good as each other: ${counts.echo} of 400`);
});

test("like Apple, a pop song beside another genre is mixed by the longer way, two pop songs never", () => {
  const drop = { level: (t) => (t < 14.4 ? -16 : -8) };
  const a = paced(2, [0, 40, 92]);
  assert.equal(planMix(a, paced(1.8, [0, 8, 16, 24], genred("Anime", drop)), BEATS).style, "filters");
  assert.match(planMix(a, paced(1.8, [0, 8, 16, 24], genred(["K-Pop", "Pop"], drop)), BEATS).style, /^(echo|reverb)$/);
  assert.notEqual(planMix(a, paced(1.8, [16, 24, 32], RISING), BEATS).kind, "glide", "no drop within its first ten bars");
});
