// A public playlist of Deezer, through its open API, and Deezer's search, which names the ISRC of a song the other
// services give without one.
import { SourceError, getJson, playlistOf, wait } from "./requests.js";

const API = "https://api.deezer.com/";
const A_PAGE = 500;
const BUSY = 4;  // Deezer answers 200 and says so in the body
const APART_MS = 110;  // 50 requests in 5 seconds are allowed
const SECOND_MS = 1000;

// Requests start one after the other, whoever asks.
let turn = Promise.resolve();
function myTurn() {
  const mine = turn;
  turn = mine.then(() => wait(APART_MS));
  return mine;
}

async function ask(path) {
  await myTurn();
  const answer = await getJson(API + path, "deezer");
  if (answer.error) throw new SourceError(answer.error.code === BUSY ? "busy" : "missing", `deezer: ${answer.error.message}`);
  return answer;
}

const RATED = { 0: false, 1: true, 3: false };  // 3: an edited version; other values: not known

const trackOf = (track) => ({
  title: String(track.title || ""),
  artists: [...new Set([track.artist?.name, ...(track.contributors || []).map(({ name }) => name)])].filter(Boolean),
  album: String(track.album?.title || ""),
  ms: (Number(track.duration) || 0) * SECOND_MS,
  explicit: RATED[track.explicit_content_lyrics] ?? (track.explicit_lyrics ? true : null),
  isrc: String(track.isrc || ""),
  upc: String(track.album?.upc || ""),
});

export async function read(id, revision) {
  const about = await ask(`playlist/${id}?limit=1`);
  if (revision && about.checksum === revision) return null;
  const all = [];
  for (let index = 0; index < (Number(about.nb_tracks) || 0); index += A_PAGE) {
    const { data = [] } = await ask(`playlist/${id}/tracks?index=${index}&limit=${A_PAGE}`);
    all.push(...data);
    if (data.length === 0) break;
  }
  const songs = all.filter((track) => Number(track.id) > 0 && track.title && track.artist?.name);  // a file of the user's own has a negative id
  return playlistOf({
    name: about.title,
    description: about.description,
    cover: about.picture_xl,
    revision: about.checksum,
    keys: songs.map((track) => String(track.id)),
    tracks: new Map(songs.map((track) => [String(track.id), trackOf(track)])),
    skipped: all.length - songs.length,
  });
}

const quoted = (text) => text.replace(/"/g, " ");

// Tracks that answer to a title and an artist, in the form of a source track.
export async function search(title, artist) {
  const exact = `artist:"${quoted(artist)}" track:"${quoted(title)}"`;
  for (const asked of [exact, `${artist} ${title}`]) {
    const { data = [] } = await ask(`search?limit=25&q=${encodeURIComponent(asked)}`);
    if (data.length > 0) return data.map(trackOf);
  }
  return [];
}
