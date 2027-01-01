// What the readers of every service share: one request, its answer as JSON, and why a reading failed.

// kind: "missing" (no such playlist, or a private one), "network", "busy" (the service refuses more requests for now),
// "changed" (an answer this version does not know how to read).
export class SourceError extends Error {
  constructor(kind, detail) {
    super(`${kind}: ${detail}`);
    this.kind = kind;
  }
}

export function checked(answer, what) {
  if (answer.status === 200) return answer.text;
  const kind = answer.status === 0 ? "network" : answer.status === 429 || answer.status >= 500 ? "busy" : answer.status === 404 || answer.status === 403 ? "missing" : "changed";
  throw new SourceError(kind, `${what}: ${answer.status} ${answer.status === 0 ? answer.text : ""}`.trim());
}

export function parsed(text, what) {
  try {
    return JSON.parse(text);
  } catch {
    throw new SourceError("changed", `${what}: not JSON`);
  }
}

export const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// Ampify refuses an element's fifth request at a time, and a file may hold many playlists: every request of this app waits
// for its turn here, and one place is left for the window that opens a file.
const AT_ONCE = 3;
const queued = [];
let running = 0;
export async function limited(ask) {
  if (running < AT_ONCE) running += 1;
  else await new Promise((resolve) => queued.push(resolve));
  try {
    return await ask();
  } finally {
    const next = queued.shift();
    if (next) next();  // takes this one's place
    else running -= 1;
  }
}
export const get = (url, options) => limited(() => Ampify.http.get(url, options));
export const post = (url, body, options) => limited(() => Ampify.http.post(url, body, options));
export const getJson = async (url, what, headers) => parsed(checked(await get(url, { headers }), what), what);

export function inGroups(list, size) {
  return Array.from({ length: Math.ceil(list.length / size) }, (_, at) => list.slice(at * size, (at + 1) * size));
}

// A playlist as every reader gives it: keys in order, one per track, and `tracks`, a Map from a key to
// { title, artists, album, ms, explicit, isrc, upc, albumUri, video } for those already read; a reader without all of them has
// `describe`. skipped: how many entries are no songs (podcasts, files of the user's own).
export const playlistOf = ({ name, description = "", cover = "", revision, keys, tracks = new Map(), skipped = 0 }) =>
  ({ name: String(name || "").trim(), description: String(description || "").trim(), cover: String(cover || ""), revision, keys, tracks, skipped });
