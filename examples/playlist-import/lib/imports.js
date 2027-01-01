// A playlist on its way in: read from its service or a file, its songs found one by one, then made at the user's word. What is
// left to check by then can wait: it is asked about again on the playlist's own page.
import { SourceError, file, limited, playlistIn, services } from "../sources/index.js";
import { alone, bring, choiceOf, first, search, tracksOf } from "./follow.js";
import * as lists from "./lists.js";

const MOST_NAME = 200;
const MOST_DESCRIPTION = 1000;
const COVER_SIDE = 600;
const cut = (text, most) => Array.from(text).slice(0, most).join("");

// state: "reading", "searching", "ready", "making", "done", "failed". wanted: made as soon as the search ends.
let jobs = [];
let count = 0;

export const all = () => jobs;
export const jobOf = (id) => jobs.find((job) => job.id === id);

function begin(fields) {
  const job = {
    id: `job-${++count}`, state: "reading", service: "file", source: "", name: "", description: "", cover: "", revision: "",
    keys: [], tracks: new Map(), songs: new Map(), choices: new Map(), skipped: 0, waitMs: 0, follow: false, wanted: false, stopped: false,
    aside: new Map(), later: new Set(), uid: "", failed: "", ...fields,
  };
  jobs = [...jobs, job];
  lists.changed();
  return job;
}

export function drop(id) {
  const job = jobOf(id);
  if (!job) return;
  job.stopped = true;
  jobs = jobs.filter((other) => other !== job);
  lists.changed();
}

const answered = (job) => job.songs.size + job.choices.size + job.aside.size;
export const progressOf = (job) => ({ done: answered(job), total: job.tracks.size });

// read: gives the name, the keys and the tracks the service or the file knows already.
async function run(job, read) {
  try {
    Object.assign(job, await read());
    lists.changed();
    const keys = [...new Set(job.keys)];
    job.tracks = await tracksOf(services[job.service] || {}, keys, job.tracks);
    for (const key of keys) {
      const picked = lists.pickOf(job.service, key);
      if (picked) {
        const [id, title, album, artwork] = picked;
        job.songs.set(key, { id, title, album, artwork });
      } else if (picked === 0) {
        job.aside.set(key, []);
      }
    }
    job.state = "searching";
    lists.changed();
    await findIn(job);
    job.state = "ready";
    if (job.wanted && !job.stopped) await make(job.id);
  } catch (error) {
    fail(job, error);
  }
  lists.changed();
}

async function findIn(job) {
  const unknown = new Map([...job.tracks].filter(([key]) => !job.songs.has(key) && !job.aside.has(key)));
  const body = { songs: {}, missing: {} };
  const waitMs = await first(() => search(body, job.service, unknown, {
    stopped: () => job.stopped,
    onSong: (key, song) => {
      if (song) job.songs.set(key, choiceOf(song));
      else if (!job.songs.has(key)) job.choices.set(key, body.missing[key].choices);
      lists.changed();
    },
  }));
  job.waitMs = waitMs || 0;
  job.later = new Set(Object.keys(body.missing).filter((key) => body.missing[key].later));
}

function fail(job, error) {
  Ampify.log(`${job.service} ${job.source}: ${error.message}`);
  job.state = "failed";
  job.failed = error.kind || "apple";
}

// Begins with a pasted link. Gives { job }, { uid } of the playlist this app made from it before, or { failed }.
export async function fromLink(text) {
  let found;
  try {
    found = await playlistIn(text);
  } catch (error) {
    return { failed: error.kind || "network" };
  }
  if (!found) return { failed: "link" };
  const made = lists.all().find(({ service, source, gone }) => service === found.service && source === found.id && !gone);
  if (made) return { uid: made.uid };
  const open = jobs.find(({ service, source, state }) => service === found.service && source === found.id && state !== "failed" && state !== "done");
  if (open) return { job: open };
  const job = begin({ service: found.service, source: found.id, follow: true });
  run(job, () => services[found.service].read(found.id));
  return { job };
}

// Begins with a file of the user's choice: one job for each playlist in it. Gives { jobs }, none when no file was chosen.
export async function fromFile() {
  let chosen;
  try {
    chosen = await Ampify.fs.openText({ types: file.TYPES });
    if (!chosen) return { jobs: [] };
    const read = file.read(chosen);
    const begun = read.map(({ name, keys, tracks }) => begin({ name, keys, tracks }));
    for (const job of begun) run(job, () => withCodes(job));
    return { jobs: begun };
  } catch (error) {
    Ampify.log("file not read: " + error.message);
    return { jobs: [], failed: error instanceof SourceError ? "file" : "open" };
  }
}

// The files of Spotify name each track by its id: its own details, the ISRC among them, find far more than a title does.
async function withCodes({ tracks }) {
  const named = [...tracks].filter(([, track]) => track.spotifyId && !track.isrc);
  if (named.length === 0) return {};
  const known = await services.spotify.describe(named.map(([, track]) => track.spotifyId)).catch(() => new Map());
  const better = new Map(tracks);
  for (const [key, track] of named) better.set(key, known.get(track.spotifyId) || track);
  return { tracks: better };
}

// The user's choice for a track of a job: a song, or null to leave it aside.
export function choose(id, key, song) {
  const job = jobOf(id);
  lists.pick(job.service, key, song);
  const choices = job.choices.get(key) || job.aside.get(key) || [];
  job.choices.delete(key);
  job.aside.delete(key);
  if (song) job.songs.set(key, song);
  else job.aside.set(key, choices);
  lists.changed();
}

export function follow(id, on) {
  jobOf(id).follow = on;
  lists.changed();
}

// After a failure: what was found is kept.
export function again(id) {
  const job = jobOf(id);
  const made = job.keys.length > 0;
  Object.assign(job, { state: made ? "searching" : "reading", failed: "" });
  lists.changed();
  run(job, () => (made ? {} : services[job.service].read(job.source)));
}

// Makes the playlist, or has it made when the search ends.
export async function make(id) {
  const job = jobOf(id);
  job.wanted = true;
  lists.changed();
  if (job.state !== "ready") return;
  job.state = "making";
  const uid = `${job.service}-${Date.now().toString(36)}-${job.id.slice(4)}`;
  const songs = Object.fromEntries([...job.songs].map(([key, song]) => [key, [song.id, song.title]]));
  const left = (found, more) => [...found].map(([key, choices]) =>
    [key, { ...job.tracks.get(key), choices, ...(job.later.has(key) ? { later: true } : {}), ...more }]);
  const missing = Object.fromEntries([...left(job.choices), ...left(job.aside, { aside: true })]);
  const made = Date.now();
  lists.save(uid, {
    service: job.service, source: job.source, name: job.name, cover: job.cover, playlist: "", follow: job.follow, revision: job.waitMs ? "" : job.revision,
    count: job.keys.length, made, checkedAt: made, missingAt: job.waitMs ? 0 : made, retryAt: job.waitMs ? made + job.waitMs : 0,
  });
  await alone(uid, async () => {
    try {
      lists.saveBody(uid, { keys: job.keys, copy: [], songs, missing, log: [] });
      const playlist = await create(job);
      lists.save(uid, { playlist, open: true });
      const { done } = await bring(uid, { made: true });
      Object.assign(job, { state: "done", uid });
      lists.changed();
      await done;
      return job.waitMs;
    } catch (error) {
      // Once the playlist is there, its list goes on by itself: trying again here would make a second one.
      if (lists.get(uid)?.playlist) {
        Object.assign(job, { state: "done", uid });
      } else {
        fail(job, error);
        lists.forget(uid);
      }
      throw error;
    }
  });
}

// Apple Music takes no playlist without a picture: the cover of its first song stands in for one that does not load.
async function create({ name, description, cover, keys, songs }) {
  const details = { name: cut(name, MOST_NAME) || "Playlist", description: cut(description, MOST_DESCRIPTION) };
  const first = keys.map((key) => songs.get(key)?.artwork).find(Boolean) || "";
  const spare = first.replace(/\/\d+x\d+(?=[a-z]*(?:-\d+)?\.\w+$)/, `/${COVER_SIDE}x${COVER_SIDE}`);
  const made = (picture) => limited(() => Ampify.playlists.create({ ...details, cover: picture }));
  if (!cover) return made(spare);
  return made(cover).catch((error) => {
    // After any other failure the playlist may be there all the same.
    if (error.name !== "CoverRefused" && error.name !== "PermissionDenied") throw error;
    Ampify.log("its cover was not taken: " + error.message);
    return made(spare);
  });
}
