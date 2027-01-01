// The parts of Import playlists (examples/playlist-import) that need neither Apple Music nor a network: reading titles,
// telling a song from another, reading files and answers of the services, and what to change in a playlist. Node only:
//
//     node --test tools/test_playlist_import.mjs

import { test } from "node:test";
import assert from "node:assert/strict";

import { bestByCode, best, closest, judge, readSong, readTrack } from "../examples/playlist-import/lib/match.js";
import { planOf, rebound, settled, shows } from "../examples/playlist-import/lib/plan.js";
import { readTitle } from "../examples/playlist-import/lib/titles.js";

const track = (title, artists, more = {}) =>
  readTrack({ title, artists: [].concat(artists), album: "", ms: 200000, explicit: false, isrc: "", ...more });
let nextId = 1000;
const song = (title, artist, more = {}) =>
  readSong({
    id: String(nextId++), isrc: "", title, artist, album: "", durationMs: 200000, rating: "", date: "2020-01-01", playable: true,
    albumArtist: artist, albumDate: "2020-01-01", compilation: false, single: false, ...more,
  });
const verdict = (a, b) => judge(a, b).refused ?? "same";

test("a title is read in its own words, guests, and versions", () => {
  assert.equal(readTitle("Faith - Remastered (Deluxe)").core, "faith");
  assert.deepEqual(readTitle("Faith - Remastered (Deluxe)").versions, {});
  assert.deepEqual(readTitle("Sicko Mode (feat. Drake) [Skrillex Remix]").guests, ["Drake"]);
  assert.deepEqual(readTitle("Sicko Mode (feat. Drake) [Skrillex Remix]").versions, { remix: ["skrillex"] });
  assert.equal(readTitle("(I Can't Get No) Satisfaction - Mono").core, "i cant get no satisfaction");
  assert.equal(readTitle("Beyoncé’s P!nk").core, "beyonces pink");
  assert.equal(readTitle("End Of The World - From “Avengers: Doomsday”").film, true);
  assert.equal(readTitle("").core, "");
});

test("the same song written another way is the same", () => {
  assert.equal(verdict(track("Shallow - Radio Edit", "Lady Gaga"), song("Shallow (Radio Edit)", "Lady Gaga")), "same");
  assert.equal(verdict(track("I Gotta Feeling", "The Black Eyed Peas"), song("I Gotta Feeling", "Black Eyed Peas")), "same");
  assert.equal(verdict(track("Stateside + Zara Larsson", ["PinkPantheress", "Zara Larsson"]), song("Stateside (feat. Zara Larsson)", "PinkPantheress")), "same");
  assert.equal(verdict(track("Side To Side", "Ariana Grande ft. Nicki Minaj"), song("Side To Side (feat. Nicki Minaj)", "Ariana Grande")), "same");
});

test("the last of several guests is one of them, and a guest named with the group is the artist credited", () => {
  const four = track("Ya Hit (feat. Drake, Travis Scott & Loe Shimmy)", ["Future", "Drake", "Travis Scott", "Loe Shimmy"]);
  assert.equal(verdict(four, song("Ya Hit (feat. Drake, Travis Scott & Loe Shimmy)", "Future", { album: "A" })), "same");
  assert.equal(verdict(four, song("Ya Hit", "Future, Drake, Travis Scott & Loe Shimmy", { album: "A" })), "same");
  assert.equal(verdict(track("Love is Blind (Feat. Jung Kook of BTS)", ["CODE KUNST", "Jung Kook"]), song("Love is Blind", "CODE KUNST & Jung Kook", { album: "A" })), "same");
  assert.equal(verdict(track("Hey Joe", "Jimi Hendrix"), song("Hey Joe", "The Jimi Hendrix Experience", { album: "A" })), "same");
  assert.equal(verdict(track("Hey Joe", "Prince"), song("Hey Joe", "Prince Royce", { album: "A" })), "credits");
  assert.equal(verdict(track("Ya Hit & Loe Shimmy", ["Future", "Loe Shimmy"]), song("Ya Hit (feat. Loe Shimmy)", "Future")), "same");
});

test("another recording is not", () => {
  const faith = track("Faith", "George Michael");
  for (const [title, artist, more, why] of [
    ["Faith (Live)", "George Michael", {}, "live"],
    ["Faith", "George Michael", { album: "Live at Wembley" }, "live"],
    ["Faith (Karaoke Version)", "George Michael", {}, "karaoke"],
    ["Faith", "George Michael", { album: "Tribute to George Michael" }, "album"],
    ["Faith", "George Michael", { durationMs: 260000 }, "duration"],
    ["Faith", "Limp Bizkit", {}, "artist"],
    ["Faithfully", "George Michael", {}, "title"],
    ["Faith (Sped Up)", "George Michael", {}, "sped"],
  ]) assert.equal(verdict(faith, song(title, artist, more)), why, title);
  assert.equal(verdict(track("HUMBLE.", "Kendrick Lamar", { explicit: true }), song("HUMBLE.", "Kendrick Lamar", { rating: "clean" })), "clean");
  assert.equal(verdict(track("Titanium (A Remix)", "Sia"), song("Titanium (B Remix)", "Sia")), "remix");
});

test("without a length, a title that says more is left to the user, and the plain one goes first", () => {
  const runaway = track("Runaway", "Kanye West", { ms: 0 });
  const interlude = song("Runaway (Interlude)", "Kanye West", { albumDate: "2000-01-01" });
  const edit = song("Runaway (Radio Edit)", "Kanye West", { albumDate: "2000-01-01" });
  const own = song("Runaway", "Kanye West");
  assert.equal(best(runaway, [interlude, edit, own]), own);
  assert.equal(best(runaway, [interlude]), null);
  assert.deepEqual(closest(runaway, [interlude], 5).map(({ id }) => id), [interlude.id]);
});

test("a tribute band is not the artist it is named after", () => {
  const band = song("Hurt", "Johnny Cash Tribute Band", { album: "Hurt" });
  assert.equal(verdict(track("Hurt", "Johnny Cash"), band), "album");
  assert.equal(verdict(track("Hurt", "Johnny Cash Tribute Band"), band), "same");
});

test("of several that fit, the source's own album wins, then no compilation", () => {
  const wanted = track("Faith", "George Michael", { album: "Faith (Deluxe Edition)" });
  const hits = song("Faith", "George Michael", { album: "80s Hits", compilation: true, albumArtist: "Various Artists" });
  const other = song("Faith", "George Michael", { album: "Twenty Five" });
  const own = song("Faith", "George Michael", { album: "Faith" });
  assert.equal(best(wanted, [hits, other, own]), own);
  assert.equal(best(wanted, [hits, other]), other);
  assert.equal(best(wanted, [{ ...own, playable: false }]), null);
});

test("an ISRC is believed only when the title or an artist agrees", () => {
  const wanted = track("Capri c'est fini", "Herve Villard", { isrc: "FRZ036500680" });
  assert.ok(bestByCode(wanted, [song("Capri c'est fini", "Hervé Vilard")]));
  assert.equal(bestByCode(wanted, [song("Something Else", "Nobody")]), null);
  assert.equal(bestByCode(wanted, [song("Capri c'est fini", "Hervé Vilard", { durationMs: 260000 })]), null);
});

test("what is left to the user starts with the nearest, each recording once", () => {
  const wanted = track("Capri c'est fini", "Herve Villard");
  const near = [1, 2].map(() => song("Capri c'est fini", "Hervé Vilard", { isrc: "FRZ036500680" }));
  const sung = song("Capri c'est fini (Karaoke Version)", "Herve Villard", { album: "Karaoke Hits" });
  const choices = closest(wanted, [sung, song("Nothing", "Like it"), ...near], 5);
  assert.deepEqual(choices.map(({ id, why }) => [id, why]), [[near[0].id, "spelling"], [sung.id, "album"]]);

  const live = track("Sicko Mode (Live)", "Travis Scott", { ms: 400000 });
  const studio = song("Sicko Mode", "Travis Scott", { durationMs: 313000 });
  const remix = song("Sicko Mode (Skrillex Remix)", "Travis Scott", { durationMs: 390000 });
  const cover = song("Sicko Mode (Instrumental)", "Some Band", { durationMs: 400000 });
  const karaoke = song("Sicko Mode (Originally Performed by Travis Scott)", "Some Band", { durationMs: 400000 });
  const mixed = song("Sicko Mode (Mixed)", "Travis Scott", { durationMs: 138000, album: "100 Best Albums (DJ Mix)" });
  assert.deepEqual(closest(live, [cover, karaoke, mixed, remix, studio], 5).map(({ id, why }) => [id, why]), [[studio.id, ""], [remix.id, ""]]);
});

// --- What to change in a playlist ---------------------------------------------------------------------------------

// Apple's playlist, as far as the commands go: each refuses what the engine would.
function playlist(ids = []) {
  let last = 0;
  let list = ids.map((id) => ({ entry: `e${++last}`, id }));
  const renamed = new Map();  // an entry moved has a new id, and its old one still names it in the commands that follow
  const placeOf = (named) => {
    let entry = named;
    while (renamed.has(entry)) entry = renamed.get(entry);
    const at = list.findIndex((item) => item.entry === entry);
    assert.ok(at >= 0, `no entry ${entry}`);
    return at;
  };
  return {
    now: () => list.map((item) => ({ ...item })),
    run({ removes, moves, adds }) {
      removes.forEach(placeOf);
      list = list.filter(({ entry }) => !removes.includes(entry));
      for (const { entries, before } of moves) {
        assert.ok(!entries.includes(before), "moved before itself");
        const places = entries.map(placeOf).sort((a, b) => a - b);  // Apple keeps the order they stand in, whatever the one asked for
        const moved = places.map((at) => list[at]);
        list = list.filter((item) => !moved.includes(item));
        const again = moved.map((item) => ({ ...item, entry: `e${++last}` }));
        moved.forEach(({ entry }, at) => renamed.set(entry, again[at].entry));
        list.splice(placeOf(before), 0, ...again);
      }
      for (const { ids: added, before } of adds) {
        list.splice(before ? placeOf(before) : list.length, 0, ...added.map((id) => ({ entry: `e${++last}`, id })));
      }
    },
    edit(change) {
      list = change(list, () => `e${++last}`);
    },
    ids: () => list.map(({ id }) => id).join(" "),
  };
}
const tracksOf = (text) => text.split(" ").filter(Boolean).map((id) => ({ key: id.toLowerCase(), id }));

// One pass: what the app does, and the copy it keeps.
function follow(apple, source, kept) {
  const now = apple.now();
  const copy = rebound({ source, copy: kept, now });
  const plan = planOf({ source, copy, now });
  apple.run(plan);
  const wanted = plan.goal.map((item) => item.id ?? now.find(({ entry }) => entry === item.entry).id);
  assert.equal(apple.ids(), wanted.join(" "));
  const known = new Set(now.map(({ entry }) => entry));
  assert.ok(shows(plan, apple.now(), known));
  const end = settled({ source, copy, goal: plan.goal, now: apple.now(), known });
  assert.deepEqual(end.late, []);
  assert.ok(end.copy.every(({ entry }) => apple.now().some((item) => item.entry === entry)) || kept.length > 0);
  return { ...end, plan };
}

test("a playlist follows what its source adds, removes and moves", () => {
  const apple = playlist();
  let { copy } = follow(apple, tracksOf("A B C A"), []);
  assert.equal(apple.ids(), "A B C A");
  ({ copy } = follow(apple, tracksOf("A X C B A Y"), copy));
  assert.equal(apple.ids(), "A X C B A Y");
  const { plan } = follow(apple, tracksOf("A X C B A Y"), copy);
  assert.deepEqual([plan.removes, plan.moves, plan.adds], [[], [], []]);
});

test("what the user added, removed or moved stays so", () => {
  const apple = playlist();
  let { copy } = follow(apple, tracksOf("A B C D"), []);
  apple.edit(([a, b, c, d], entry) => [b, { entry: entry(), id: "MINE" }, a, d].filter((item) => item !== c));
  ({ copy } = follow(apple, tracksOf("A B C D"), copy));
  assert.equal(apple.ids(), "B MINE A D");
  ({ copy } = follow(apple, tracksOf("A B C D E"), copy));
  assert.equal(apple.ids(), "B MINE A D E");
  follow(apple, tracksOf("D A B C E"), copy);  // now the source has another order
  assert.equal(apple.ids(), "D A B MINE E");
});

test("a song Apple does not take is not taken for another", () => {
  const source = tracksOf("A B C");
  const goal = source;
  const now = [{ entry: "1", id: "A" }, { entry: "2", id: "C" }];
  const { copy, refused } = settled({ source, copy: [], goal, now, known: new Set() });
  assert.deepEqual(copy.map(({ key, entry }) => key + entry), ["a1", "c2"]);
  assert.deepEqual(refused, ["b"]);
});

test("a song Apple lists under another id still belongs to its track", () => {
  const source = tracksOf("A B C");
  const now = [{ entry: "1", id: "A" }, { entry: "2", id: "B-HERE" }, { entry: "3", id: "C" }];
  const { copy, refused } = settled({ source, copy: [], goal: source, now, known: new Set() });
  assert.deepEqual(copy.map(({ entry }) => entry), ["1", "2", "3"]);
  assert.deepEqual(refused, []);
  const moved = now.map(({ id }, at) => ({ entry: `new${at}`, id }));
  assert.deepEqual(rebound({ source, copy, now: moved }).map(({ entry }) => entry), ["new0", "new1", "new2"]);
});

test("songs Apple put in another order are put right, and the user's own stay after theirs", () => {
  const apple = playlist(["A", "MINE"]);
  const source = tracksOf("A B C D E F");
  const now = apple.now();
  const copy = rebound({ source, copy: [], now });
  const plan = planOf({ source, copy, now });
  apple.run(plan);
  assert.equal(apple.ids(), "A B C D E F MINE");
  apple.edit((list) => [list[0], list[4], list[5], list[1], list[2], list[3], list[6]]);  // the last ones came first
  const end = settled({ source, copy, goal: plan.goal, now: apple.now(), known: new Set(now.map(({ entry }) => entry)) });
  const before = new Set(apple.now().map(({ entry }) => entry));
  apple.run({ removes: [], moves: end.late, adds: [] });
  assert.equal(apple.ids(), "A B C D E F MINE");
  assert.ok(shows({ removes: [], goal: end.goal }, apple.now(), before));
  const last = settled({ source, copy: end.copy, goal: end.goal, now: apple.now(), known: before });
  const next = planOf({ source, copy: last.copy, now: apple.now() });
  assert.deepEqual([next.removes, next.moves, next.adds], [[], [], []]);
});

test("a song moved has a new entry, and is not taken for the same song added elsewhere", () => {
  const apple = playlist();
  let { copy } = follow(apple, tracksOf("A B C"), []);
  const source = tracksOf("C A B C");
  ({ copy } = follow(apple, source, copy));
  assert.equal(apple.ids(), "C A B C");
  assert.deepEqual(copy.map(({ entry }) => entry), apple.now().map(({ entry }) => entry));
  const plan = planOf({ source, copy, now: apple.now() });
  assert.deepEqual([plan.removes, plan.moves, plan.adds], [[], [], []]);
});

test("after a stop in the middle, nothing is added twice", () => {
  const apple = playlist(["MINE"]);
  const source = tracksOf("A B C D");
  const plan = planOf({ source, copy: [], now: apple.now() });
  apple.run({ ...plan, adds: [{ ids: plan.adds[0].ids.slice(0, 2), before: plan.adds[0].before }] });
  follow(apple, source, []);
  assert.equal(apple.ids(), "A B C D MINE");
});

test("a copy that was lost is found again in the playlist", () => {
  const apple = playlist(["A", "MINE", "B", "C"]);
  follow(apple, tracksOf("A B C D"), []);
  assert.equal(apple.ids(), "A MINE B C D");
});

test("a playlist read before Apple wrote the changes is not taken for the new one", () => {
  const now = [{ entry: "1", id: "A" }, { entry: "2", id: "B" }];
  const source = tracksOf("A C");
  const copy = [{ key: "a", id: "A", entry: "1" }, { key: "b", id: "B", entry: "2" }];
  const plan = planOf({ source, copy, now });
  const known = new Set(["1", "2"]);
  assert.equal(shows(plan, now, known), false);
  assert.equal(shows(plan, [now[0], { entry: "3", id: "C" }], known), true);
});

test("any change of any list ends with the source's tracks, and the user's own", () => {
  let seed = 7;
  const random = (below) => (seed = (seed * 48271) % 2147483647) % below;
  const names = "ABCDEFGHIJKLMNOP".split("");
  for (let round = 0; round < 400; round++) {
    const apple = playlist();
    let copy = [];
    let mine = [];
    for (let pass = 0; pass < 5; pass++) {
      const source = Array.from({ length: random(14) }, () => names[random(names.length)]).map((id) => ({ key: id.toLowerCase(), id: random(9) ? id : "" }));
      ({ copy } = follow(apple, source, copy));
      const expected = [...source.map(({ id }) => id).filter(Boolean), ...mine].sort();
      assert.deepEqual(apple.now().map(({ id }) => id).sort(), expected);
      if (random(2)) {
        apple.edit((list, entry) => {
          const at = random(list.length + 1);
          mine = [...mine, `own${round}-${pass}`];
          return [...list.slice(0, at), { entry: entry(), id: mine[mine.length - 1] }, ...list.slice(at)];
        });
      }
    }
  }
});
