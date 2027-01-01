// A public playlist of Spotify, without an account: its embed page gives a guest token, the playlist service the order of
// every track, and the metadata service their details, with the ISRC that Apple knows the same recording by.
import { allOf, fieldsOf, firstOf, textOf } from "./protobuf.js";
import { SourceError, checked, get, getJson, inGroups, parsed, playlistOf, post } from "./requests.js";

const EMBED = "https://open.spotify.com/embed/";
const SERVICE = "https://spclient.wg.spotify.com/";
const TRACK = "spotify:track:";
const ALBUM = "spotify:album:";
const A_GROUP = 400;  // entries of one metadata request; its body holds 64 KB at most
const TOKEN_MARGIN_MS = 60000;
const TOKEN_TRIES = 5;
const DIGITS = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
const ID_LENGTH = 22;

let token = { value: "", until: 0 };

// What the embed page of a playlist or of a track says of it; the page brings a fresh token too.
async function embedded(path) {
  const page = checked(await get(EMBED + path), "embed");
  const data = /<script id="__NEXT_DATA__"[^>]*>([\s\S]*?)<\/script>/.exec(page);
  const props = data && parsed(data[1], "embed").props?.pageProps;
  if (!props) throw new SourceError("changed", "embed: no data");
  if (props.status === 404 || props.status === 403) throw new SourceError("missing", "embed");
  const session = props.state?.settings?.session;
  if (!session?.accessToken) throw new SourceError("changed", "embed: no token");
  token = { value: session.accessToken, until: Number(session.accessTokenExpirationTimestampMs) || 0 };
  return props.state.data?.entity || {};
}

const signed = (accept) => ({ headers: { authorization: "Bearer " + token.value, accept } });
const fresh = () => token.until - TOKEN_MARGIN_MS > Date.now();

async function playlistAnswer(id, query = "") {
  return getJson(`${SERVICE}playlist/v2/playlist/${id}${query}`, "playlist", signed("application/json").headers);
}

// The playlist, or null when it is still at `revision`.
export async function read(id, revision) {
  if (revision) {
    if (!fresh()) await embedded("playlist/" + id);
    if ((await playlistAnswer(id, "?from=0&length=0")).revision === revision) return null;
  }
  const shown = await embedded("playlist/" + id);
  const answer = await playlistAnswer(id);
  const items = answer.contents?.items;
  if (!Array.isArray(items)) {
    if (answer.length === 0) return playlistOf({ name: answer.attributes?.name, revision: answer.revision, keys: [] });
    throw new SourceError("changed", "playlist: no entries");
  }
  const keys = items.map(({ uri }) => String(uri)).filter((uri) => uri.startsWith(TRACK)).map((uri) => uri.slice(TRACK.length));
  return playlistOf({
    name: answer.attributes?.name || shown.name,
    description: answer.attributes?.description,
    cover: shown.coverArt?.sources?.[0]?.url,
    revision: answer.revision,
    keys,
    skipped: items.length - keys.length,
  });
}

// uri → the fields of each track or album Spotify knows.
async function metadata(uris, kind) {
  const found = new Map();
  for (const group of inGroups(uris, A_GROUP)) {
    const body = {
      header: { country: "US", catalogue: "premium" },
      entityRequest: group.map((entityUri) => ({ entityUri, query: [{ extensionKind: kind }] })),
    };
    const answer = await post(SERVICE + "extended-metadata/v0/extended-metadata", body, { ...signed("application/x-protobuf"), binary: true });
    for (const list of allOf(fieldsOf(checked(answer, "metadata")), 2)) {
      for (const entry of allOf(fieldsOf(list), 3)) {
        const fields = fieldsOf(entry);
        const wrapped = firstOf(fields, 3);
        const value = wrapped && firstOf(fieldsOf(wrapped), 2);
        if (value) found.set(textOf(firstOf(fields, 2, "")), fieldsOf(value));
      }
    }
  }
  return found;
}

const nameOf = (bytes) => textOf(firstOf(fieldsOf(bytes), 2, ""));
const codeOf = (fields, kind) => {
  const codes = allOf(fields, 10).map(fieldsOf);
  const code = codes.find((entry) => firstOf(entry, 1) === kind);
  return code ? textOf(firstOf(code, 2, "")) : "";
};

// The 16 bytes of an id as it is written in an address.
function idOf(bytes) {
  let value = 0n;
  for (const byte of bytes) value = value * 256n + BigInt(byte.charCodeAt(0));
  let id = "";
  for (; value > 0n; value /= 62n) id = DIGITS[Number(value % 62n)] + id;
  return id.padStart(ID_LENGTH, "0");
}

function trackOf(fields) {
  const album = fieldsOf(firstOf(fields, 3, ""));
  const length = firstOf(fields, 7, 0);
  return {
    title: textOf(firstOf(fields, 2, "")),
    artists: allOf(fields, 4).map(nameOf).filter(Boolean),
    album: textOf(firstOf(album, 2, "")),
    albumUri: album.has(1) ? ALBUM + idOf(firstOf(album, 1)) : "",
    ms: length % 2 === 0 ? length / 2 : 0,  // zigzag: an odd one is negative
    explicit: firstOf(fields, 9, 0) !== 0,
    isrc: codeOf(fields, "isrc"),
  };
}

// A token from the page of one of these tracks: that of a track taken down has none.
async function tokenFrom(keys) {
  for (const [at, key] of keys.entries()) {
    try {
      return await embedded("track/" + key);
    } catch (error) {
      if (error.kind !== "missing" || at === keys.length - 1) throw error;
    }
  }
}

// key → track, for the keys Spotify still knows.
export async function describe(keys) {
  const unique = [...new Set(keys)];
  if (unique.length === 0) return new Map();
  if (!fresh()) await tokenFrom(unique.slice(0, TOKEN_TRIES));
  const found = await metadata(unique.map((key) => TRACK + key), "TRACK_V4");
  const tracks = [...found].map(([uri, fields]) => [uri.slice(TRACK.length), trackOf(fields)]);
  return new Map(tracks.filter(([, track]) => track.title && track.artists.length > 0));
}

// albumUri → UPC, the code of the album in every shop.
export async function albumCodes(uris) {
  const unique = [...new Set(uris.filter(Boolean))];
  if (unique.length === 0) return new Map();
  const found = await metadata(unique, "ALBUM_V4");
  return new Map([...found].map(([uri, fields]) => [uri, codeOf(fields, "upc")]).filter(([, code]) => code));
}
