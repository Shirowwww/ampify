// The services a playlist can come from, and what a pasted link names.
import * as deezer from "./deezer.js";
import * as file from "./file.js";
import { SourceError, get } from "./requests.js";
import * as spotify from "./spotify.js";
import * as youtube from "./youtube.js";

export const services = {
  spotify: { name: "Spotify", ...spotify, link: (id) => `https://open.spotify.com/playlist/${id}` },
  deezer: { name: "Deezer", ...deezer, link: (id) => `https://www.deezer.com/playlist/${id}` },
  youtube: { name: "YouTube Music", ...youtube, link: (id) => `https://music.youtube.com/playlist?list=${id}` },
};
export { inGroups, limited, wait } from "./requests.js";
export { file, SourceError };

const LINKS = [
  ["spotify", /(?:open\.spotify\.com\/(?:intl-[\w-]+\/)?(?:embed\/)?(?:user\/[^/]+\/)?playlist\/|spotify:(?:user:[^:]+:)?playlist:)([0-9A-Za-z]{22})(?![0-9A-Za-z])/],
  ["deezer", /deezer\.com\/(?:[a-z]{2}\/)?playlist\/(\d{1,20})(?!\d)/],
  ["youtube", /(?:music|www|m)?\.?youtu(?:be\.com|\.be)\/\S*[?&]list=([\w-]{10,64})/],
];
const SHORT = /^(?:https?:\/\/)?((?:link\.deezer\.com|deezer\.page\.link|spotify\.link|spotify\.app\.link)\/\S+)$/;
const MOST_HOPS = 3;

const named = (text) => {
  for (const [service, pattern] of LINKS) {
    const id = pattern.exec(text)?.[1];
    if (id) return { service, id };
  }
  return null;
};

// Whether a text looks like a link this app reads, without asking anyone.
export const isLink = (text) => Boolean(named(text) || SHORT.test(text.trim()));

// { service, id } of the playlist a link names, short links followed; null when it names none.
export async function playlistIn(text) {
  let link = text.trim();
  for (let hop = 0; hop < MOST_HOPS; hop++) {
    const found = named(link);
    if (found) return found;
    const short = SHORT.exec(link);
    if (!short) return null;
    const answer = await get("https://" + short[1]);
    if (answer.location) link = answer.location;
    else if (answer.status === 0) throw new SourceError("network", "short link");
    else return named(answer.text);
  }
  return null;
}
