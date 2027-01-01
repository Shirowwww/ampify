// Playlists in a file: the CSV of Exportify, Soundiiz or TuneMyMusic, the JSON Spotify sends with a user's data, an M3U,
// or one "Artist - Title" a line.
import { words } from "../lib/titles.js";
import { SourceError, playlistOf } from "./requests.js";

export const TYPES = ["csv", "json", "m3u", "m3u8", "txt", "tsv"];
const SPOTIFY_TRACK = /(?:spotify:track:|open\.spotify\.com\/(?:intl-\w+\/)?track\/)([0-9A-Za-z]{22})/;
const SPOTIFY_ID = /^[0-9A-Za-z]{22}$/;
const ISRC = /^[A-Z]{2}[A-Z0-9]{3}\d{7}$/;

// The names each column goes by, in words() form, the surest first.
const COLUMNS = {
  title: ["track name", "title", "track title", "song", "song name", "name", "track", "titre"],
  artist: ["artist name s", "artist names", "artist name", "artists", "artist", "artiste"],
  album: ["album name", "album", "album title"],
  length: ["duration ms", "track duration ms", "duration", "length", "time"],
  isrc: ["isrc"],
  link: ["track uri", "spotify uri", "spotify id", "uri", "url", "link", "track url"],
  explicit: ["explicit"],
  playlist: ["playlist name", "playlist"],
};

// The rows of a CSV, quotes and line breaks inside them included.
function rowsOf(text, separator) {
  const rows = [];
  let row = [];
  let cell = "";
  let quoted = false;
  for (let i = 0; i < text.length; i++) {
    const at = text[i];
    if (quoted) {
      if (at !== '"') cell += at;
      else if (text[i + 1] === '"') cell += text[++i];
      else quoted = false;
    } else if (at === '"' && cell === "") {
      quoted = true;
    } else if (at === separator) {
      row.push(cell);
      cell = "";
    } else if (at === "\n") {
      rows.push([...row, cell]);
      row = [];
      cell = "";
    } else if (at !== "\r") {
      cell += at;
    }
  }
  if (cell || row.length > 0) rows.push([...row, cell]);
  return rows.filter((cells) => cells.some((value) => value.trim()));
}

// "225000", "157s", "3:45" and "00:03:45" in ms; a plain number is in ms only when the column says so.
function lengthOf(text, inMs) {
  const value = String(text || "").trim();
  if (value.includes(":")) return value.split(":").reduce((total, part) => total * 60 + (Number(part) || 0), 0) * 1000;
  const number = parseFloat(value) || 0;
  return Math.round(inMs || (number > 10000 && !/s$/i.test(value)) ? number : number * 1000);
}

const artistsOf = (credit) => String(credit || "").split(credit.includes(";") ? /\s*;\s*/ : /\s*,\s*/).filter(Boolean);
const spotifyIdOf = (link) => SPOTIFY_TRACK.exec(link)?.[1] || (SPOTIFY_ID.test(link) ? link : "");

function trackOf({ title, artist, album = "", ms = 0, isrc = "", link = "", explicit = null }) {
  const code = isrc.replace(/[^A-Za-z0-9]/g, "").toUpperCase();
  return {
    title: String(title || "").trim(), artists: artistsOf(String(artist || "").trim()), album: String(album || "").trim(),
    ms, explicit, isrc: ISRC.test(code) ? code : "", spotifyId: spotifyIdOf(String(link || "").trim()),
  };
}

function readTable(text) {
  const firstLine = text.slice(0, text.indexOf("\n") + 1 || text.length);
  const separator = [",", ";", "\t"].reduce((best, next) => (firstLine.split(next).length > firstLine.split(best).length ? next : best));
  const [header, ...rows] = rowsOf(text, separator);
  const names = (header || []).map(words);
  const at = {};
  for (const column of Object.keys(COLUMNS)) at[column] = names.indexOf(COLUMNS[column].find((name) => names.includes(name)));
  if (at.title < 0 || at.artist < 0) return null;
  const inMs = at.length >= 0 && names[at.length].endsWith("ms");
  const cell = (row, column) => (at[column] >= 0 ? row[at[column]] || "" : "");
  return rows.map((row) => ({
    playlist: cell(row, "playlist").trim(),
    ...trackOf({
      title: cell(row, "title"), artist: cell(row, "artist"), album: cell(row, "album"), ms: lengthOf(cell(row, "length"), inMs),
      isrc: cell(row, "isrc"), link: cell(row, "link"),
      explicit: /^(true|1|yes)$/i.test(cell(row, "explicit")) ? true : /^(false|0|no)$/i.test(cell(row, "explicit")) ? false : null,
    }),
  }));
}

// What Spotify sends with a user's data: Playlist1.json, and YourLibrary.json for the liked songs.
function readAccount(data) {
  const listed = (Array.isArray(data.playlists) ? data.playlists : []).flatMap(({ name, items }) =>
    (items || []).filter((item) => item.track).map(({ track }) => ({
      playlist: String(name || ""),
      ...trackOf({ title: track.trackName, artist: track.artistName, album: track.albumName, link: track.trackUri }),
    })));
  const liked = (Array.isArray(data.tracks) ? data.tracks : []).map((track) => ({
    playlist: "", ...trackOf({ title: track.track, artist: track.artist, album: track.album, link: track.uri }),
  }));
  return [...listed, ...liked];
}

function readLines(text) {
  const tracks = [];
  for (const line of text.split(/\r?\n/)) {
    const [, seconds, named] = /^#EXTINF:\s*(-?\d+)[^,]*,(.*)$/.exec(line) || [];
    const shown = named || (line.startsWith("#") || /^[a-z]:\\|^https?:|[\\/].*\.\w{2,4}$/i.test(line) ? "" : line);
    const [, artist, title] = /^(.+?)\s+[-–—]\s+(.+)$/.exec(shown.trim()) || [];
    if (title) tracks.push({ playlist: "", ...trackOf({ title, artist, ms: Math.max(0, Number(seconds) || 0) * 1000 }) });
  }
  return tracks;
}

function rowsIn(text) {
  if (/^\s*[{[]/.test(text)) {
    try {
      return readAccount(JSON.parse(text));
    } catch {
      return [];
    }
  }
  return (!text.startsWith("#EXTM3U") && readTable(text)) || readLines(text);
}

// The playlists of a file, each under its name or the file's.
export function read({ name, text }) {
  const rows = rowsIn(text).filter((track) => track.title && track.artists.length > 0);
  if (rows.length === 0) throw new SourceError("changed", "file: no track found");
  const title = name.replace(/\.\w+$/, "").replace(/_/g, " ").trim();
  const byName = new Map();
  for (const { playlist, ...track } of rows) {
    const under = playlist || title;
    if (!byName.has(under)) byName.set(under, []);
    byName.get(under).push(track);
  }
  return [...byName].map(([under, tracks]) => {
    const keys = tracks.map((track) => track.spotifyId || track.isrc || [words(track.title), ...track.artists.map(words), words(track.album)].join("|"));
    return playlistOf({ name: under, revision: "", keys, tracks: new Map(tracks.map((track, at) => [keys[at], track])) });
  });
}
