// What this app remembers of the playlists it made. The list itself is in storage. What is large goes to the cache, and losing
// it costs the journal only: the copy is found again in the playlist (rebound, plan.js).
//
// A list: { uid, service, source, name, cover, playlist, follow, revision, count, missing, made, checkedAt, missingAt, retryAt,
//   failed, tries, hold, gone, open, later, unseen }. source: its id at the service, "" for a file. playlist: its id at Apple, "" while it is
//   being made. hold: how many songs would go, waiting for the user's yes. open: changes were begun and not read back yet.
//   later: a track was not searched for, since Apple refused. unseen: the last songs added did not show.
// A body: { keys, copy, songs, missing, log }. songs: key → [id, title]. missing: key → the track, with choices, later, refused
//   or aside (the user left it out).

const MOST_PICKS = 2000;
const MOST_LOGGED = 30;

const listed = Ampify.storage;
const kept = Ampify.cache;
let lists = listed.get("lists", []);
let picks = listed.get("picks", {});  // "service:key" → [id, title, album, artwork], or 0 for a track left aside

const watchers = new Set();
let telling = null;
const TELL_MS = 60;  // songs are found many at a time: the page is drawn once for all

export function changed() {
  telling ??= setTimeout(() => {
    telling = null;
    watchers.forEach((watcher) => watcher());
  }, TELL_MS);
}

export function watch(watcher) {
  watchers.add(watcher);
  return () => watchers.delete(watcher);
}

export const all = () => lists;
export const get = (uid) => lists.find((list) => list.uid === uid);

// Keeps the fields given; a list not known yet comes first.
export function save(uid, fields) {
  const known = get(uid);
  lists = known ? lists.map((list) => (list === known ? { ...list, ...fields } : list)) : [{ uid, ...fields }, ...lists];
  listed.set("lists", lists);
  changed();
}

// The cache takes 1 MB for one value, in bytes: what is longer is kept in pieces. A piece that is gone takes the part with it.
const PIECE = 250000;
const parts = ["copy", "songs", "rest"];
const partOf = (part, uid) => `${part}-${uid}`;
const pieceOf = (name, at) => `${name}-${at}`;

function drop(name, from = 0) {
  for (let at = from; at < kept.get(name, 0); at++) kept.remove(pieceOf(name, at));
}

function keep(name, value) {
  const text = JSON.stringify(value);
  const count = Math.ceil(text.length / PIECE);
  drop(name, count);
  const whole = Array.from({ length: count }, (_, at) => kept.set(pieceOf(name, at), text.slice(at * PIECE, (at + 1) * PIECE)));
  return kept.set(name, count) && whole.every(Boolean);
}

function read(name) {
  const pieces = Array.from({ length: kept.get(name, 0) }, (_, at) => kept.get(pieceOf(name, at), null));
  return pieces.length === 0 || pieces.includes(null) ? {} : JSON.parse(pieces.join(""));
}

export function forget(uid) {
  lists = lists.filter((list) => list.uid !== uid);
  listed.set("lists", lists);
  for (const name of parts.map((part) => partOf(part, uid))) {
    drop(name);
    kept.remove(name);
  }
  changed();
}

export function bodyOf(uid) {
  const [{ keys = [], copy = [] }, songs, { missing = {}, log = [] }] = parts.map((part) => read(partOf(part, uid)));
  return { keys, songs, missing, log, copy: copy.map(([key, id, entry, as]) => ({ key, id, entry, as })) };
}

// Throws when it could not be kept: nothing is to be changed in a playlist from what is not written down.
export function saveBody(uid, { keys, copy, songs, missing, log }) {
  const values = [
    { keys, copy: copy.map(({ key, id, entry, as }) => (as ? [key, id, entry, as] : [key, id, entry])) },
    songs,
    { missing, log: log.slice(0, MOST_LOGGED) },
  ];
  const whole = parts.map((part, at) => keep(partOf(part, uid), values[at])).every(Boolean);
  if (!whole) throw new Error("the list could not be kept");
  const open = Object.values(missing).filter((track) => !track.aside);
  save(uid, { missing: open.length, later: open.some((track) => track.later) });
}

// What the user chose for a track holds for every playlist it is in: a song, 0 to leave it aside, undefined without a choice.
export const pickOf = (service, key) => picks[`${service}:${key}`];

export function pick(service, key, song) {
  const { [`${service}:${key}`]: _, ...others } = picks;
  const rest = Object.entries(others).slice(1 - MOST_PICKS);
  picks = Object.fromEntries([...rest, [`${service}:${key}`, song ? [song.id, song.title, song.album, song.artwork] : 0]]);
  listed.set("picks", picks);
}
