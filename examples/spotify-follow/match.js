// Which song of Spotify's is the one Apple Music plays. Nothing close is taken for it: another recording would be a listen of
// a song nobody heard.
const CLOSE_MS = 2500;  // the same recording, cut a little differently
const VERSION = /(?:[\p{L}\p{N}]+ )?remix\b|\b(?:live|acoustic|instrumental|demo|karaoke|cover|slowed|sped|reverb|unplugged|orchestral|piano|a ?cappella|extended|re ?recorded|taylors version)\b/gu;
const GUESTS = /\s*[([]?\b(feat|ft|featuring|with)\b\.?\s.*$/i;
const ASIDE = /\s*[([][^)\]]*[)\]]|\s+-\s+.*$/g;  // "(Live)", " - Remastered 2011"

const words = (text) => text.normalize("NFKD").replace(/\p{M}/gu, "").toLowerCase().replace(/['’]/g, "").replace(/[^\p{L}\p{N}]+/gu, " ").trim();
const squeezed = (text) => words(text).replace(/ /g, "");
const core = (title) => title.replace(GUESTS, "").replace(ASIDE, "").trim() || title;
const versions = (title) => [...new Set(words(title.replace(GUESTS, "")).match(VERSION) ?? [])].sort().join();
const lead = (artist) => artist.split(/,| & | feat\.? | x /i)[0].trim() || artist;
const holds = (text, name) => name !== "" && ` ${words(text)} `.includes(` ${name} `);

export const wordsFor = ({ title, artist }) => `${core(title)} ${lead(artist)}`;

// The best of `songs` (Ampify.spotify.search) for a song of the player's that lasts durationMs, or null.
export function sameSong(track, durationMs, songs) {
  const rank = (song) => [
    Number(Boolean(track.contentRating) && song.explicit !== (track.contentRating === "explicit")),
    Number(squeezed(song.album) !== squeezed(track.album)), Math.abs(song.durationMs - durationMs),
  ];
  const fits = songs.filter((song) => squeezed(core(song.title)) === squeezed(core(track.title))
    && versions(song.title) === versions(track.title)
    && song.artists.some((artist) => holds(track.artist, words(artist)) || squeezed(artist) === squeezed(lead(track.artist)))
    && Math.abs(song.durationMs - durationMs) <= CLOSE_MS);
  const before = (a, b) => {
    const at = a.findIndex((value, i) => value !== b[i]);
    return at < 0 ? 0 : a[at] - b[at];
  };
  return fits.map((song) => ({ song, rank: rank(song) })).sort((a, b) => before(a.rank, b.rank))[0]?.song ?? null;
}
