// A public playlist of YouTube Music, as its own page reads it. It gives no ISRC, and many entries are clips, whose
// length says nothing of the song's.
import { squeezed } from "../lib/titles.js";
import { SourceError, checked, parsed, playlistOf, post } from "./requests.js";

const BROWSE = "https://music.youtube.com/youtubei/v1/browse?prettyPrint=false";
const ORIGIN = "https://music.youtube.com";
const CLIENT = { clientName: "WEB_REMIX", clientVersion: "1.20261215.01.00", hl: "en" };
const MOST_PAGES = 100;  // of 100 tracks
const ARTIST_PAGE = "MUSIC_PAGE_TYPE_ARTIST";
const ALBUM_PAGE = "MUSIC_PAGE_TYPE_ALBUM";
const SONG = "MUSIC_VIDEO_TYPE_ATV";  // the recording itself, with a still cover
const SENT_BY_A_USER = "MUSIC_VIDEO_TYPE_UGC";

// Every value under `name`, at any depth: where YouTube puts things changes more often than how it calls them.
function named(value, name, found = []) {
  if (!value || typeof value !== "object") return found;
  for (const key of Object.keys(value)) {
    if (key === name) found.push(value[key]);
    else named(value[key], name, found);
  }
  return found;
}

async function browse(what, visitorData) {
  const body = { context: { client: visitorData ? { ...CLIENT, visitorData } : CLIENT }, ...what };
  return parsed(checked(await post(BROWSE, body, { headers: { origin: ORIGIN } }), "youtube"), "youtube");
}

const runsOf = (holder) => holder?.text?.runs || [];
const plain = (runs) => (runs || []).map(({ text }) => text).join("");
const pageOf = (run) => named(run.navigationEndpoint?.browseEndpoint, "pageType")[0];

// "4:13" in ms.
const lengthOf = (text) => text.split(":").reduce((total, part) => total * 60 + (Number(part) || 0), 0) * 1000;

function trackOf(item) {
  const columns = (item.flexColumns || []).map(({ musicResponsiveListItemFlexColumnRenderer: column }) => runsOf(column));
  const [titleRuns = [], ...others] = columns;
  const links = others.flat();
  const kind = named(titleRuns, "musicVideoType")[0] || SONG;
  const length = lengthOf(plain(runsOf(item.fixedColumns?.[0]?.musicResponsiveListItemFixedColumnRenderer)));
  let title = plain(titleRuns);
  let artists = links.filter((run) => pageOf(run) === ARTIST_PAGE).map(({ text }) => text);
  if (artists.length === 0) artists = plain(others[0]).split(/\s*[,&•]\s*/).filter(Boolean);
  // "Artist - Title": a clip's own title, under the name of whoever sent it.
  if (kind !== SONG) title = title.split(/\s+\|\s+/)[0];  // "Title | Official Video"
  const [, before, after] = /^(.+?)\s+[-–—]\s+(.+)$/.exec(title) || [];
  if (kind !== SONG && after) {
    const known = artists.some((artist) => squeezed(before).includes(squeezed(artist)));
    if (known || kind === SENT_BY_A_USER) {
      title = after;
      if (!known) artists = before.split(/\s*[,&]\s*|\s+x\s+/i);
    }
  }
  return {
    title,
    artists,
    album: links.find((run) => pageOf(run) === ALBUM_PAGE)?.text || "",
    ms: kind === SONG ? length : 0,
    explicit: named(item.badges, "iconType").includes("MUSIC_EXPLICIT_BADGE") ? true : null,
    isrc: "",
    video: kind !== SONG,
  };
}

export async function read(id, revision) {
  let answer = await browse({ browseId: "VL" + id });
  const visitor = answer.responseContext?.visitorData;
  const head = named(answer, "musicResponsiveHeaderRenderer")[0];
  if (!head) throw new SourceError("missing", "youtube");
  const keys = [];
  const tracks = new Map();
  let skipped = 0;
  for (let page = 0; page < MOST_PAGES; page++) {
    const shelf = named(answer, "musicPlaylistShelfRenderer")[0] || named(answer, "appendContinuationItemsAction")[0];
    for (const item of named(shelf, "musicResponsiveListItemRenderer")) {
      const key = item.playlistItemData?.videoId;
      const track = key && trackOf(item);
      if (!track || !track.title || track.artists.length === 0) {
        skipped += 1;
        continue;
      }
      keys.push(key);
      tracks.set(key, track);
    }
    const next = named(named(shelf, "continuationItemRenderer")[0], "token")[0];
    if (!next) break;
    answer = await browse({ continuation: next }, visitor);
  }
  const now = Ampify.crypto.md5(keys.join(","));
  if (revision && revision === now) return null;
  return playlistOf({
    name: plain(head.title?.runs),
    description: plain(named(head.description, "description")[0]?.runs),
    cover: head.thumbnail?.musicThumbnailRenderer?.thumbnail?.thumbnails?.at(-1)?.url,
    revision: now,
    keys,
    tracks,
    skipped,
  });
}
