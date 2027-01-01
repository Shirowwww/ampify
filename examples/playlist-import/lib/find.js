// Finds the songs of a list in Apple's catalog, the surest way first: the ISRC, the code of the album, an ISRC that Deezer
// gives for the same title, then Apple's own search, which takes few requests. What fits nothing for sure is left to the user.
import { search as searchDeezer } from "../sources/deezer.js";
import { SourceError, get, inGroups, limited, wait } from "../sources/requests.js";
import { NEAR, best, bestByCode, closest, judge, onAnotherAlbum, onCollection, readSong, readTrack, searches } from "./match.js";

const A_GROUP = 25;  // codes in one request to Apple
const WORKERS = 3;  // tracks looked for at the same time
const AGAIN_MS = 1500;
const MOST_CODES = 5;  // recordings of one title that Deezer may name
const MOST_SEARCHES = 3;
const MOST_CHOICES = 5;
const COVER_SIDE = 120;

// What is left is not begun once one fails.
async function inParallel(list, work) {
  const queue = [...list];
  await Promise.all(Array.from({ length: Math.min(WORKERS, queue.length) }, async () => {
    while (queue.length > 0) {
      await work(queue.shift()).catch((error) => {
        queue.length = 0;
        throw error;
      });
    }
  }));
}

// Songs by their codes; a request that fails is made once more.
async function songsBy(kind, codes) {
  const ask = () => limited(() => Ampify.music.songs({ [kind]: codes }, { size: COVER_SIDE }));
  try {
    return (await ask().catch(() => wait(AGAIN_MS).then(ask))).map(readSong);
  } catch (error) {
    throw new SourceError("network", error.message);
  }
}

async function songsByAll(kind, codes) {
  const byCode = new Map();
  await inParallel(inGroups([...new Set(codes)], A_GROUP), async (group) => {
    for (const song of await songsBy(kind, group)) {
      const code = plainCode(song[kind]);
      byCode.set(code, [...(byCode.get(code) || []), song]);
    }
  });
  return byCode;
}
// A UPC is written with or without the zeros before it.
const plainCode = (code) => String(code || "").replace(/^0+/, "").toUpperCase();
const sentUpc = (code) => plainCode(code).padStart(12, "0");

// A track of Deezer in the form of a song, to be judged like one.
const asSong = (track) => readSong({
  id: "0", title: track.title, artist: track.artists.join(", "), album: track.album, durationMs: track.ms, rating: track.explicit ? "explicit" : "",
  isrc: track.isrc, playable: true, compilation: false, albumArtist: track.artists[0], albumDate: "", date: "",
});

async function codesFromDeezer(track) {
  const title = track.title.split(/\s+-\s+|[([|]/)[0].trim() || track.title;
  const found = (await searchDeezer(title, track.artists[0])).filter(({ isrc }) => isrc);
  // Apple may credit the guests where Deezer does not, and give another length: the songs of the near ones are judged too.
  const judged = found.map((other) => ({ isrc: other.isrc, refused: judge({ ...track, explicit: null }, asSong(other)).refused }));
  const sure = judged.filter(({ refused }) => !refused);
  const near = judged.filter(({ refused }) => NEAR.includes(refused));
  return [...new Set([...sure, ...near].map(({ isrc }) => isrc))].slice(0, MOST_CODES);
}

// Apple has two searches, each with a limit of its own. Every element of Ampify shares the catalog's; the public one of the
// iTunes Store spares it, but never names an explicit song, only its clean version.
const SHOP = "https://itunes.apple.com/search?entity=song&limit=25";
const SHOP_APART_MS = 3000;  // Apple's own advice: about 20 a minute
const SHOP_REST_MS = 30 * 60000;
let shopFreeAt = 0;

async function searchShop(asked, stopped) {
  if (shopFreeAt - Date.now() > SHOP_APART_MS) return null;
  while (Date.now() < shopFreeAt && !stopped()) await wait(Math.min(shopFreeAt - Date.now(), SHOP_APART_MS));
  shopFreeAt = Date.now() + SHOP_APART_MS;
  const answer = await get(`${SHOP}&country=${Ampify.storefront || "us"}&term=${encodeURIComponent(asked)}`);
  if (answer.status !== 200) {
    shopFreeAt = Date.now() + SHOP_REST_MS;
    return null;
  }
  const ids = (JSON.parse(answer.text).results || []).map(({ trackId }) => String(trackId || "")).filter(Boolean);
  return ids.length > 0 ? songsBy("ids", ids) : [];
}

// The songs a search finds, { songs, waitMs }. The shop does not have all of Apple Music: the catalog is asked too when nothing
// there `fits`. waitMs: how long the catalog refuses searches, when explicit songs may be
// missing for that. Rejects when neither search answers, with waitMs on the error when that is all there is to it.
async function searchApple(asked, explicit, stopped, fits) {
  const spared = explicit === false ? await searchShop(asked, stopped) : null;
  if (spared && fits(spared)) return { songs: spared, waitMs: 0 };
  try {
    const found = await limited(() => Ampify.music.search(asked, { size: COVER_SIDE }));
    return { songs: [...(spared || []), ...found.map(readSong)], waitMs: 0 };
  } catch (error) {
    const songs = error.waitMs && !spared ? await searchShop(asked, stopped) : spared;
    if (!songs || !error.waitMs) throw error;
    return { songs, waitMs: error.waitMs };
  }
}

// For a search the user types: what Apple has, as it comes.
export async function searchFor(asked) {
  const { songs } = await searchApple(asked, null, () => false, () => true);
  return songs.filter(({ playable }) => playable).slice(0, MOST_CHOICES);
}

// tracks: a Map from a key to a source track. options: { albumCodes, onFound(key, song), onLeft(key, songs, later), stopped() }.
// later: Apple refused to search for it.
// Every key gets one of the two calls, unless stopped. Resolves with { waitMs }: how long Apple refuses searches, 0 when
// every track was searched for. Rejects with a SourceError when Apple cannot be reached.
export async function findSongs(tracks, { albumCodes, onFound, onLeft, stopped = () => false }) {
  const all = [...tracks].map(([key, track]) => ({ key, track: readTrack(track) }));

  const byIsrc = await songsByAll("isrc", all.map(({ track }) => track.isrc).filter(Boolean));
  const second = [];
  for (const entry of all) {
    entry.song = bestByCode(entry.track, byIsrc.get(plainCode(entry.track.isrc)) || []);
    if (entry.song && !onAnotherAlbum(entry.track, entry.song)) onFound(entry.key, entry.song);
    else second.push(entry);
  }
  if (stopped()) return { waitMs: 0 };

  // The album itself: for a song Apple has under another ISRC, and to put the others on the right album.
  const uris = second.map(({ track }) => track.albumUri).filter(Boolean);
  const codes = albumCodes && uris.length > 0 ? await albumCodes(uris) : new Map();
  const upcOf = ({ upc, albumUri }) => plainCode(upc || codes.get(albumUri));
  const byUpc = await songsByAll("upc", second.map(({ track }) => upcOf(track)).filter(Boolean).map(sentUpc));
  let left = [];
  for (const entry of second) {
    const song = best(entry.track, byUpc.get(upcOf(entry.track)) || []) || entry.song;
    if (song) onFound(entry.key, song);
    else left.push(entry);
  }

  const byHand = [];
  await inParallel(left, async (entry) => {
    if (stopped()) return;
    // Without Deezer, Apple's search is still there.
    const named = await codesFromDeezer(entry.track).catch(() => []);
    entry.seen = named.length > 0 ? await songsBy("isrc", named) : [];
    entry.song = best(entry.track, entry.seen);
    if (entry.song && !onCollection(entry.track, entry.song)) onFound(entry.key, entry.song);
    else byHand.push(entry);
  });

  let waitMs = 0;
  left = all.filter((entry) => byHand.includes(entry));  // in the order of the list
  await inParallel(left, async ({ key, track, seen, song: before }) => {
    if (stopped()) return;
    let song = before;
    let refusedMs = 0;
    for (const asked of searches(track).slice(0, MOST_SEARCHES)) {
      if (stopped()) break;
      try {
        const found = await searchApple(asked, track.explicit, stopped, (songs) => best(track, songs));
        seen.push(...found.songs);
        refusedMs = found.waitMs;
      } catch (error) {
        if (!error.waitMs) throw error.kind ? error : new SourceError("network", error.message);
        refusedMs = error.waitMs;
        break;
      }
      song = best(track, seen) || before;
      // A clean version alone may only mean that the explicit one was not named.
      if (song?.rating === "clean" && refusedMs > 0) song = null;
      if (song) break;
    }
    if (!song && stopped()) return;
    if (song) {
      onFound(key, song);
    } else {
      waitMs = Math.max(waitMs, refusedMs);
      onLeft(key, closest(track, seen, MOST_CHOICES), refusedMs > 0);
    }
  });
  return { waitMs: stopped() ? 0 : waitMs };
}
