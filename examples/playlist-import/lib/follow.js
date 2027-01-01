// Brings Apple's playlist to what its source says now: reads the source, finds the songs that are new, makes the changes and
// reads the playlist back. Nothing is lost by a stop at any point: the next pass starts from the playlist as it is.
import { SourceError, inGroups, limited, services, wait } from "../sources/index.js";
import { findSongs } from "./find.js";
import * as lists from "./lists.js";
import { planOf, rebound, settled, shows } from "./plan.js";

const MINUTE_MS = 60000;
const HOUR_MS = 60 * MINUTE_MS;
const EVERY_MS = 6 * HOUR_MS;
const MISSING_EVERY_MS = 24 * HOUR_MS;  // a song may come out at Apple later
const RETRY_MS = 15 * MINUTE_MS;  // doubled at each failure, up to EVERY_MS
const PAUSED_MS = 2 * MINUTE_MS;
const FIRST_MS = MINUTE_MS;
const APART_MS = 20000;
const IDLE_MS = 5 * MINUTE_MS;

const A_CALL = 1000;
const READ_MS = 3000;
const SHOWN_MS = 25000;  // Apple Music writes its library file about 15 s after a change
const LATEST_MS = MINUTE_MS;
const SAME_READS = 3;

const FEW_REMOVED = 10;
const MOST_TITLES = 30;
const MOST_CHOICES = 5;

const api = Object.fromEntries(["list", "tracks", "add", "move", "remove", "edit"].map((name) =>
  [name, (...given) => limited(() => Ampify.playlists[name](...given))]));
const isAside = (service, key) => lists.pickOf(service, key) === 0;
const songOf = (service, key, songs) => lists.pickOf(service, key) || songs[key];

// One search at a time: what the user asks for goes before the passes of the background, which stop for it.
let last = Promise.resolve();
let asked = 0;
export function inTurn(work) {
  const run = last.then(work);
  last = run.catch(() => {});
  return run;
}
export async function first(work) {
  asked += 1;
  try {
    return await inTurn(work);
  } finally {
    asked -= 1;
  }
}

// The entries of a playlist, null when it is gone.
async function entriesOf(playlist) {
  const tracks = await api.tracks(playlist);
  return tracks && tracks.map(({ entry, catalogId }) => ({ entry, id: catalogId }));
}

async function carryOut(playlist, { removes, moves, adds }) {
  for (const group of inGroups(removes, A_CALL)) await api.remove(playlist, group);
  for (const { entries, before } of moves) {
    for (const group of inGroups(entries, A_CALL)) await api.move(playlist, group, { before });
  }
  for (const { ids, before } of adds) {
    for (const group of inGroups(ids, A_CALL)) await api.add(playlist, group, before ? { before } : {});
  }
}

// The playlist once Apple Music wrote the changes down, or as it stays when it did not take them all.
async function readBack(playlist, plan, known) {
  const begun = Date.now();
  let seen = "";
  let same = 0;
  for (;;) {
    await wait(READ_MS);
    const now = await entriesOf(playlist);
    if (now && shows(plan, now, known)) return now;
    const text = JSON.stringify(now);
    same = text === seen ? same + 1 : 0;
    seen = text;
    const elapsed = Date.now() - begun;
    const moved = now && (now.length !== known.size || now.some(({ entry }) => !known.has(entry)));
    if ((moved && elapsed > SHOWN_MS && same >= SAME_READS) || elapsed > LATEST_MS) return now;
  }
}

const some = (titles) => ({ count: titles.length, titles: titles.slice(0, MOST_TITLES) });

// Puts the songs of `body.keys` in the playlist. options: { sure: whatever goes, made: it was just made, empty }.
// Resolves once everything was sent; `done` resolves once the playlist was read back.
export async function bring(uid, { sure = false, made = false } = {}) {
  const list = lists.get(uid);
  const body = lists.bodyOf(uid);
  const source = body.keys.map((key) => ({ key, id: String(songOf(list.service, key, body.songs)?.[0] || "") }));
  const now = made ? [] : await entriesOf(list.playlist);
  if (!now) {
    lists.save(uid, { gone: true, follow: false, open: false });
    return { done: Promise.resolve() };
  }
  const copy = rebound({ source, copy: body.copy, now });
  const plan = planOf({ source, copy, now });
  const { removes, moves, adds } = plan;
  if (!sure && removes.length > FEW_REMOVED && removes.length > copy.length / 2) {
    lists.save(uid, { hold: removes.length });
    return { done: Promise.resolve() };
  }
  if (removes.length + moves.length + adds.length === 0) {
    lists.saveBody(uid, { ...body, copy });
    lists.save(uid, { hold: 0, open: false });
    return { done: Promise.resolve() };
  }

  const titleOf = (key) => String(songOf(list.service, key, body.songs)?.[1] || "");
  const keyOf = new Map(copy.map(({ entry, key }) => [entry, key]));
  lists.saveBody(uid, { ...body, copy });
  lists.save(uid, { hold: 0, open: true });
  await carryOut(list.playlist, plan);

  const finish = async () => {
    const known = new Set(now.map(({ entry }) => entry));
    const after = await readBack(list.playlist, plan, known);
    if (!after || removes.some((entry) => after.some((item) => item.entry === entry))) throw new SourceError("apple", "the changes do not show");
    // None of the songs: Apple may only be late to write them down. The next pass sees whether it took them.
    if (adds.length > 0 && !list.unseen && after.every(({ entry }) => known.has(entry))) {
      lists.save(uid, { unseen: true });
      throw new SourceError("apple", "the songs do not show");
    }
    const { copy: next, refused, late, goal } = settled({ source, copy, goal: plan.goal, now: after, known });
    const turnedDown = new Set(refused);
    const fresh = lists.bodyOf(uid);  // the user may have chosen a song meanwhile
    const songs = Object.fromEntries(Object.entries(fresh.songs).filter(([key]) => !turnedDown.has(key)));
    const missing = { ...fresh.missing };
    for (const key of turnedDown) missing[key] = { title: titleOf(key), artists: [], refused: true };
    const added = plan.goal.filter(({ key }) => key && !turnedDown.has(key)).map(({ key }) => titleOf(key));
    const entry = { at: Date.now(), first: made, added: some(added), removed: some(removes.map((item) => titleOf(keyOf.get(item)))), moved: moves.length > 0 };
    lists.saveBody(uid, { ...fresh, copy: next, songs, missing, log: [entry, ...fresh.log] });
    if (late.length > 0) {
      const before = new Set(after.map(({ entry }) => entry));
      await carryOut(list.playlist, { removes: [], moves: late, adds: [] });
      const end = await readBack(list.playlist, { removes: [], goal }, before);
      if (end) lists.saveBody(uid, { ...lists.bodyOf(uid), copy: settled({ source, copy: next, goal, now: end, known: before }).copy });
    }
    lists.save(uid, { open: false, unseen: false, last: { at: entry.at, first: made, added: added.length, removed: removes.length } });
  };
  return { done: finish() };
}

// What a page needs of a song the user may choose.
export const choiceOf = ({ id, title, artist, album, durationMs, artwork, why = "" }) => ({ id, title, artist, album, durationMs, artwork, why });

// Searches for tracks and keeps the answers in `body`. Resolves with how long Apple refuses searches (0: every track was
// searched for), or null when it was stopped.
export async function search(body, service, tracks, { stopped, onSong = () => {} }) {
  let answered = 0;
  const { waitMs } = await findSongs(tracks, {
    albumCodes: services[service]?.albumCodes,
    stopped,
    onFound: (key, song) => {
      answered += 1;
      body.songs[key] = [song.id, song.title];
      delete body.missing[key];
      onSong(key, song);
    },
    onLeft: (key, songs, later) => {
      answered += 1;
      const { title, artists, album, ms, explicit, isrc, upc, video } = tracks.get(key);
      body.missing[key] = { title, artists, album, ms, explicit, isrc, upc, video, choices: songs.slice(0, MOST_CHOICES).map(choiceOf), ...(later ? { later } : {}) };
      onSong(key, null);
    },
  });
  return answered < tracks.size ? null : waitMs;
}

// The tracks of `keys`, as a Map, from what the service just said, or asked for now.
export async function tracksOf(service, keys, known) {
  const unread = keys.filter((key) => !known.has(key));
  const read = unread.length > 0 && service.describe ? await service.describe(unread) : new Map();
  return new Map(keys.map((key) => [key, known.get(key) || read.get(key)]).filter(([, track]) => track));
}

async function pass(uid, { sure, byUser }) {
  const list = lists.get(uid);
  const service = services[list.service];
  const body = lists.bodyOf(uid);
  const answer = service ? await service.read(list.source, body.keys.length > 0 ? list.revision : "") : null;
  const keys = answer ? answer.keys : body.keys;
  const again = byUser || Date.now() - (list.missingAt || 0) > MISSING_EVERY_MS;
  const wanted = [...new Set(keys)].filter((key) =>
    !songOf(list.service, key, body.songs) && !isAside(list.service, key) && (!body.missing[key] || body.missing[key].later || again));
  const known = new Map(Object.entries(body.missing).filter(([, track]) => !track.refused));
  for (const [key, track] of answer?.tracks || []) known.set(key, track);
  const tracks = wanted.length > 0 ? await tracksOf(service || {}, wanted, known) : new Map();
  const turn = byUser ? first : inTurn;
  const waitMs = tracks.size === 0 ? 0 : await turn(() => search(body, list.service, tracks, { stopped: () => !byUser && asked > 0 }));

  const held = new Set(keys);
  const missing = Object.fromEntries(Object.entries(body.missing).filter(([key]) => held.has(key) && !lists.pickOf(list.service, key)));
  lists.saveBody(uid, { ...body, keys, missing });
  const whole = waitMs === 0;
  if (answer && answer.name !== list.name) await rename(list, answer.name);
  lists.save(uid, {
    ...(answer ? { name: answer.name || list.name, cover: answer.cover || list.cover, revision: whole ? answer.revision : "", count: keys.length } : {}),
    ...(again && whole ? { missingAt: Date.now() } : {}),
  });
  await (await bring(uid, { sure })).done;
  // Songs the last search left out stay in the playlist's file until no source names them.
  const end = lists.bodyOf(uid);
  lists.saveBody(uid, { ...end, songs: Object.fromEntries(Object.entries(end.songs).filter(([key]) => held.has(key))) });
  return whole ? 0 : waitMs || PAUSED_MS;
}

// A playlist the user gave a name of their own keeps it.
async function rename(list, name) {
  const mine = name && (await api.list()).find(({ id }) => id === list.playlist);
  if (mine && mine.name === list.name) await api.edit(list.playlist, { name });
}

const busy = new Set();
export const isBusy = (uid) => busy.has(uid);

// Runs `work` for a list, alone; what fails is kept with the list, and tried again later. Work that checked the source gives
// how long to wait before the next time, 0 for the usual.
export async function alone(uid, work) {
  if (busy.has(uid) || !lists.get(uid)) return;
  busy.add(uid);
  lists.changed();
  try {
    const waitMs = await work();
    const checked = waitMs === undefined ? {} : { checkedAt: Date.now() };
    if (lists.get(uid)) lists.save(uid, { ...checked, retryAt: waitMs ? Date.now() + waitMs : 0, failed: "", tries: 0 });
  } catch (error) {
    const { tries = 0 } = lists.get(uid) || {};
    const next = Math.min(RETRY_MS * 2 ** tries, EVERY_MS);
    Ampify.log(`${uid}: ${error.message}`);
    if (lists.get(uid)) lists.save(uid, { failed: error.kind || "apple", tries: tries + 1, retryAt: Date.now() + next });
  } finally {
    busy.delete(uid);
    lists.changed();
  }
}

export const check = (uid, { sure = false, byUser = false } = {}) => alone(uid, () => pass(uid, { sure, byUser }));

// The user's choice for a track of a list: a song, or null to leave the track aside.
export function choose(uid, key, song) {
  const { service } = lists.get(uid);
  const body = lists.bodyOf(uid);
  const { [key]: track, ...missing } = body.missing;
  lists.pick(service, key, song);
  lists.saveBody(uid, { ...body, missing: song ? missing : { ...missing, [key]: { ...track, aside: true } } });
  if (!song) return Promise.resolve();
  lists.save(uid, { open: true });  // put in later when the list is busy
  return alone(uid, async () => {
    await (await bring(uid)).done;
  });
}

// The playlist of a list that a stop left without its id: Apple may have made it, under that name.
async function adopt() {
  const unfinished = lists.all().filter(({ playlist }) => !playlist);
  if (unfinished.length === 0) return;
  const taken = new Set(lists.all().map(({ playlist }) => playlist));
  const mine = (await api.list()).filter((playlist) => playlist.mine && !taken.has(playlist.id));
  for (const { uid, name } of unfinished) {
    if (busy.has(uid)) continue;
    const at = mine.findIndex((playlist) => playlist.name === name);
    if (at < 0) lists.forget(uid);
    else lists.save(uid, { playlist: mine.splice(at, 1)[0].id, open: true });
  }
}

// A playlist from a file is done once every track was searched for.
const isDue = ({ uid, playlist, follow, open, later, gone, hold, retryAt, checkedAt }) =>
  playlist && !gone && !hold && !busy.has(uid) && (follow || open || later) && Date.now() >= (retryAt || (open ? 0 : checkedAt + EVERY_MS));

// Passes over what is followed, one list after the other, for as long as Apple Music runs. Returns what ends them.
export function keepFollowing() {
  let timer = null;
  const turn = async () => {
    await adopt().catch((error) => Ampify.log("playlists not read: " + error.message));
    const next = asked === 0 && lists.all().find(isDue);
    if (next) await check(next.uid);
    timer = setTimeout(turn, next ? APART_MS : IDLE_MS);
  };
  timer = setTimeout(turn, FIRST_MS);
  return () => clearTimeout(timer);
}
