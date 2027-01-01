// Is this song of Apple's the one the service names, and which of its albums fits best. No network, no state: the rules
// were measured on 525 songs of seven public playlists.
//
// A source track: { title, artists, album, ms, explicit, isrc, video }; explicit is null when the service does not say, ms
// 0 when it is not known, video true for a clip. A song: what Ampify.music.songs gives.
import { VERSION_KINDS, albumNames, namesIn, readTitle, squeezed, withGuest, words } from "./titles.js";

const CLOSE_MS = 2000;  // the same recording, cut a little differently
const FAR_MS = 3000;  // further, it is another one
const LETTERS_PER_SLIP = 6;  // "Herve Villard" for "Hervé Vilard"
const SAME_CODE_MS = 10000;  // with the same ISRC, a longer silence at the end

const OTHER_KIND = /\b(karaoke|tribute|dj mix|lullaby|lullabies|made famous|in the style of|8 ?bit|covers?|megamix)\b/;
const LIVE_ALBUM = /^live\b|\blive (at|in|from|on)\b|\blive$|\ben vivo\b|\bunplugged\b/;
const HITS = /\b(hits|best of|essentials?|now thats what|greatest|anthology|collection|playlist|party|workout|chill|summer|christmas|top \d+|\d{2}s)\b/;
const REMASTERED = /remaster/i;
const UNDATED = "9999";

// What the rules need to know of each side, read once.
export function readTrack(track) {
  const artists = track.artists.flatMap((artist) => artist.split(/\s+(?:feat\.?|ft\.?|featuring)\s+/i));
  const title = withGuest(track.title, artists);
  return { ...track, artists, title, read: readTitle(title), albums: albumNames(track.album), albumWords: words(track.album) };
}
export const readSong = (song) => ({ ...song, read: readTitle(song.title), albums: albumNames(song.album), albumWords: words(song.album) });

const holds = (text, name) => ` ${text} `.includes(` ${name} `) || (name.length > 3 && text.replace(/ /g, "").includes(name.replace(/ /g, "")));
const albumLevel = (track, song) => (track.albums[0] === song.albums[0] ? 0 : track.albums[1] === song.albums[1] ? 1 : 2);

// "title" when they are not the same title, "extra" when one says more and no length tells whether it is another recording.
function titlesDiffer(track, song, apartMs) {
  const [a, b] = [track.read, song.read];
  const whole = ({ core, extra }) => [core, ...extra].join("").replace(/ /g, "");
  if (squeezed(a.core) !== squeezed(b.core)) return whole(a) === whole(b) ? "" : "title";
  if ([...a.extra].sort().join("\n") === [...b.extra].sort().join("\n")) return "";
  if ((a.extra.length > 0 && b.extra.length > 0) || apartMs > CLOSE_MS) return "title";
  return track.ms ? "" : "extra";
}

function versionsDiffer(track, song, apartMs) {
  const [a, b] = [{ ...track.read.versions }, { ...song.read.versions }];
  // A live album says it for its songs.
  if (a.live && !b.live && LIVE_ALBUM.test(song.albumWords)) b.live = [];
  if (b.live && !a.live && LIVE_ALBUM.test(track.albumWords)) a.live = [];
  for (const kind of new Set([...Object.keys(a), ...Object.keys(b)])) {
    const [mine, theirs] = [a[kind], b[kind]];
    if (mine && theirs) {
      const named = ["remix", "version", "edit"].includes(kind) && mine.length + theirs.length > 0;
      if (named && !mine.some((word) => theirs.includes(word))) return kind;
    } else if (!(["edit", "session"].includes(kind) && apartMs <= CLOSE_MS && (mine || theirs).length === 0)) {
      return kind;
    }
  }
  return "";
}

const versionsOf = ({ read }) => Object.keys(read.versions).sort().join();
const sameVersions = (track, song) => versionsOf(track) === versionsOf(song);

// "The Black Eyed Peas" are also "Black Eyed Peas".
const bare = (name) => name.replace(/^the (?=.)/, "");

// How many letters to change, add or drop to go from one name to the other.
function lettersApart(a, b) {
  let row = Array.from({ length: b.length + 1 }, (_, i) => i);
  for (let i = 1; i <= a.length; i++) {
    const next = [i];
    for (let j = 1; j <= b.length; j++) next.push(Math.min(row[j] + 1, next[j - 1] + 1, row[j - 1] + Number(a[i - 1] !== b[j - 1])));
    row = next;
  }
  return row[b.length];
}
const nearlyNamed = (a, b) => lettersApart(a, b) <= Math.floor(Math.max(a.length, b.length) / LETTERS_PER_SLIP);

// Who is missing on Apple's side and who is only there; or `refused`, when the main artist is not the same.
function creditsOf(track, song) {
  const shown = words(song.artist) + " " + words(song.title);
  const theirs = [...namesIn(song.artist), ...song.read.guests.flatMap(namesIn)].map(bare);
  const credited = track.artists.map(words);
  // "Jung Kook of BTS", when "Jung Kook" is credited, is nobody else.
  const guests = track.read.guests.flatMap(namesIn).filter((name) => !credited.some((artist) => artist !== name && holds(name, artist)));
  const ours = [...credited, ...guests].map(bare);
  const known = ours.join(" ") + " " + words(track.title);
  const lead = bare(words(song.artist));
  const leads = ours.some((name) => lead.startsWith(name) || squeezed(lead) === squeezed(name));
  if (!leads && !(holds(shown, ours[0]) && theirs.length > 0 && holds(known, theirs[0]))) {
    if (holds(shown, ours[0])) return { refused: "credits" };
    return { refused: theirs.some((name) => nearlyNamed(name, ours[0])) ? "spelling" : "artist" };
  }
  // A label or a film credited as an artist is not one Apple would name.
  const brand = (name) => track.read.film || track.albumWords.includes(name) || song.albumWords.includes(name);
  return {
    missing: [...new Set(ours.slice(1))].filter((name) => !holds(shown, name) && !brand(name)),
    // "The Jimi Hendrix Experience" is no guest of "Jimi Hendrix"; a name of one word is too short to tell.
    added: theirs.filter((name) => !holds(known, name) && !(ours[0].includes(" ") && name.startsWith(ours[0] + " "))),
    several: ours.length > 1,
    ours,
  };
}

// { rank } when the song is the one, smaller ranks fitting better; else { refused }, why not.
export function judge(track, song) {
  const apartMs = track.ms ? Math.abs(track.ms - song.durationMs) : 0;
  const title = titlesDiffer(track, song, apartMs);
  if (title) return { refused: title };
  if (OTHER_KIND.test(song.albumWords) && !OTHER_KIND.test(track.albumWords)) return { refused: "album" };
  // "Johnny Cash Tribute Band" begins with the name asked for.
  if (OTHER_KIND.test(words(song.artist)) && !OTHER_KIND.test(words(track.artists.join(" ")))) return { refused: "album" };
  if (LIVE_ALBUM.test(song.albumWords) && !track.read.versions.live && !LIVE_ALBUM.test(track.albumWords)) return { refused: "live" };
  const version = versionsDiffer(track, song, apartMs);
  if (version) return { refused: version };
  const credits = creditsOf(track, song);
  if (credits.refused) return credits;
  if (apartMs > FAR_MS) return { refused: "duration" };
  const { missing, added, several, ours } = credits;
  const level = albumLevel(track, song);
  // Every artist the service names is there, and Apple names more: the same song, credited in full.
  const inFull = added.length > 0 && missing.length === 0 && several && track.ms && apartMs <= CLOSE_MS && !track.video;
  if (missing.length + added.length > 0 && !inFull && !(level < 2 && apartMs <= CLOSE_MS)) return { refused: "credits" };
  const clean = song.rating === "clean";
  if (track.explicit && clean) return { refused: "clean" };
  const rated = track.explicit === null ? clean : track.explicit !== (song.rating === "explicit");
  return {
    rank: [
      Number(rated), Number(!track.ms && !sameVersions(track, song)), level, Number(song.compilation || !ours.some((name) => holds(words(song.albumArtist), name))),
      Number(HITS.test(song.albumWords)), missing.length + added.length,
      Number(REMASTERED.test(track.title) !== REMASTERED.test(song.title)), Math.floor(apartMs / 1000),
      song.albumDate || song.date || UNDATED, song.album.length, Number(song.id),
    ],
  };
}

function compare(a, b) {
  for (let i = 0; i < a.length; i++) {
    if (a[i] !== b[i]) return a[i] < b[i] ? -1 : 1;
  }
  return 0;
}
const first = (ranked) => (ranked.length > 0 ? ranked.reduce((best, next) => (compare(next.rank, best.rank) < 0 ? next : best)).song : null);

// The song that fits best, or null.
export function best(track, songs) {
  return first(songs.filter((song) => song.playable).map((song) => ({ song, ...judge(track, song) })).filter(({ rank }) => rank));
}

// The same among songs with the track's own ISRC. The code is not proof enough by itself, since labels reuse some: the
// title or an artist has to agree, and the length.
export function bestByCode(track, songs) {
  const ranked = [];
  for (const song of songs) {
    if (!song.playable) continue;
    const { rank, refused } = judge(track, song);
    if (rank) {
      ranked.push({ song, rank: [0, ...rank] });
      continue;
    }
    if (["album", "djmix", "karaoke"].includes(refused)) continue;
    const shown = words(song.artist) + " " + words(song.title);
    const agrees = squeezed(track.read.core) === squeezed(song.read.core) || track.artists.some((artist) => holds(shown, words(artist)));
    const apartMs = track.ms ? Math.abs(track.ms - song.durationMs) : 0;
    if (!agrees || apartMs > SAME_CODE_MS) continue;
    ranked.push({
      song,
      rank: [1, Number(track.explicit === true && song.rating === "clean"), albumLevel(track, song), Number(song.compilation), 0, 0, 0,
        Math.floor(apartMs / 1000), song.date || UNDATED, song.album.length, Number(song.id)],
    });
  }
  return first(ranked);
}

// Whether the song sits on another album than the service's: another way may find the right one.
export const onAnotherAlbum = (track, song) => albumLevel(track, song) === 2;

// Whether the song is there on a compilation, when the service names no album to prefer: its own may be found by a search.
export const onCollection = (track, song) =>
  !track.album && (song.compilation || HITS.test(song.albumWords) || !track.artists.some((artist) => holds(words(song.albumArtist), words(artist))));

// Refusals that leave a fair chance: the song itself, under a slightly other name, length or rating.
export const NEAR = ["clean", "credits", "spelling", "duration", "live"];

// What sets a song apart, when it is the song that has it: a studio song offered for a live one is not "live".
function oddityOf(song, refused) {
  const { versions } = song.read;
  const ofItsOwn = !VERSION_KINDS.has(refused) || versions[refused] || (refused === "live" && LIVE_ALBUM.test(song.albumWords));
  return ofItsOwn ? refused : "";
}

// What the user may pick from when nothing fits for sure: songs of that title by that artist, the closest first, each
// recording once.
export function closest(track, songs, count) {
  const near = songs.filter((song) => song.playable).map((song) => {
    const { rank, refused = "" } = judge(track, song);
    const imitation = song.read.versions.karaoke && !track.artists.some((artist) => holds(words(song.artist), words(artist)));
    const cut = song.read.versions.djmix && !track.read.versions.djmix;  // two minutes of it, out of a DJ's mix
    const another = refused === "title" || imitation || cut || creditsOf(track, song).refused === "artist";
    const apartS = track.ms ? Math.round(Math.abs(track.ms - song.durationMs) / 1000) : 0;
    const versions = Object.keys(song.read.versions).filter((kind) => !track.read.versions[kind]).length;
    return { song: { ...song, why: oddityOf(song, refused) }, far: rank ? 0 : another ? 3 : NEAR.includes(refused) ? 1 : 2, versions, apartS };
  });
  const listed = new Set();
  const once = ({ song }) => !listed.has(song.isrc || song.id) && listed.add(song.isrc || song.id);
  return near.filter(({ far }) => far < 3)
    .sort((a, b) => a.far - b.far || a.versions - b.versions || a.apartS - b.apartS || Number(HITS.test(a.song.albumWords)) - Number(HITS.test(b.song.albumWords)))
    .filter(once).slice(0, count).map(({ song }) => song);
}

// "Faith - Remastered (Live)" is looked for as "Faith".
export const plainTitle = (title) => title.split(/\s+-\s+/)[0].replace(/\s*[([].*$/, "").trim() || title;

// What to ask a search for, the best wording first.
export function searches(track) {
  const [artist, second] = track.artists;
  const core = plainTitle(track.title);
  const { versions, extra } = track.read;
  const asked = [`${core} ${artist}`, `${track.title} ${artist}`];
  if (Object.keys(versions).length + extra.length > 0) asked.unshift(track.title.replace(/[()[\]]/g, "") + " " + artist);
  if (second) asked.push(`${core} ${second}`);
  if (track.album) asked.push(core + " " + track.album.replace(/[([].*/, "").trim());
  return [...new Set(asked)];
}
