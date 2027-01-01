// Reading a song's title the way people do: "Faith - Remastered (feat. X) [Live]" is the song "faith", with X, live.
// Services write the same song differently, so titles are compared by what this finds in them. No network, no state.

const LETTERS = {
  "’": "'", "‘": "'", "`": "'", "´": "'", "“": '"', "”": '"', "–": "-", "—": "-", "ß": "ss", "ø": "o", "æ": "ae",
  "œ": "oe", "đ": "d", "ł": "l", "ı": "i", "$": "s", "&": " and ", "®": "", "™": "",
};
const TO_REPLACE = new RegExp("[" + Object.keys(LETTERS).join("") + "]", "g");
// Accents and the vowel points of Arabic and Hebrew: a service may leave them out. The marks of other scripts are letters.
const ACCENTS = /[\u0300-\u036f\u0591-\u05c7\u064b-\u065f\u0670\u3099\u309a]/g;

const folded = (text) => String(text || "")
  .toLowerCase()
  .replace(TO_REPLACE, (letter) => LETTERS[letter])
  .normalize("NFKD")
  .replace(ACCENTS, "")
  .replace(/(?<=[\p{L}\p{N}])!(?=[\p{L}\p{N}])/gu, "i");  // P!nk

// The words of a text: lower case, without accents or punctuation, one space between them.
export const words = (text) => folded(text).replace(/'/g, "").replace(/[^\p{L}\p{N}\p{M}]+/gu, " ").trim();
export const squeezed = (text) => words(text).replace(/ /g, "");

const FEATURE = /^(feat|ft|featuring|with|w|prod|produced)\b/;
const FROM_A_FILM = /^(from|theme from|main theme|music from|as (heard|featured|seen)|(the )?original (motion picture |television |broadway |cast )?(soundtrack|score|recording))\b|\b(soundtrack|ost)$|motion picture/;
// What a service adds without naming another recording.
const SAME_RECORDING = /^((the )?(explicit|clean|dirty|amended)( version)?|(album|single|original|standard|lp|main|stereo|mono)( version| mix| single)*|bonus( track)?|(\d{4} )?(digital(ly)? )?remaster(ed)?( \d{4})?( version)?|remastered in \d{4}|(\d{4} )?(stereo|mono)( (mix|remaster(ed)?|version))*( \d{4})?|deluxe.*|official.*|lyrics?( video)?|audio|visuali[sz]er|music video|video|hd|hq|4k|single|ep)$/;
// What names another recording of the song, the first that fits.
const VERSIONS = Object.entries({
  live: /\b(live|en vivo|ao vivo|en directo|unplugged|in concert)\b/,
  djmix: /\bmixed\b/,
  karaoke: /\b(karaoke|backing track|made famous|in the style of|tribute|originally performed|cover)\b/,
  instrumental: /\b(instrumental|inst)\b/,
  acappella: /\b(a ?cappella|acapella)\b/,
  acoustic: /\b(acoustic|acustico|stripped|piano|orchestral|orchestra|symphonic|strings)\b/,
  sped: /\b(sped up|speed up|nightcore|spedup)\b/,
  slowed: /\b(slowed|reverb|chopped|screwed)\b/,
  demo: /\b(demo|voice memo|rough|early take|take \d+|outtake|alternate|alternative|alt)\b/,
  rerecorded: /\b(taylors version|re ?recorded|rerecorded|rerecording)\b/,
  edit: /\b(edit|short version|radio version)\b/,
  remix: /\b(remix|rmx|mix|rework|bootleg|vip|flip|dub|club|extended|mashup|refix|redux)\b/,
  session: /\b(session|sessions|spotify singles|apple music|triple j|bbc)\b/,
  commentary: /\b(commentary|interview)\b/,
  version: /\b(version|ver)\b/,
});
export const VERSION_KINDS = new Set(VERSIONS.map(([kind]) => kind));
const COMMON = new Set("the a an of and official version ver remix mix edit radio extended club dub in at on original".split(" "));

const MARK = "\u0000";  // stands for a part in brackets while the rest is read
const MARKS = /\u0000(\d+)/g;
const withoutMarks = (text) => text.replace(MARKS, " ");

// Takes the parts in brackets out of a title, innermost first: [the title with marks, the parts].
function bracketsOf(title) {
  const parts = [];
  let text = title;
  for (let before = null; before !== text;) {
    before = text;
    text = text.replace(/[([{]([^()[\]{}]*)[)\]}]/g, (_, part) => ` ${MARK}${parts.push(part) - 1} `);
  }
  return [text, parts];
}

// What a title says: its own words, the guests as written, the versions it names with their words ("remix" → the
// remixer), whether it says it comes from a film, and the parts that are none of these.
export function readTitle(title) {
  const [text, parts] = bracketsOf(String(title || "").replace(/[–—]/g, "-"));
  const found = { core: "", extra: [], guests: [], versions: {}, film: false };

  const understood = (part) => {
    const said = words(withoutMarks(part));
    if (!said) return true;
    if (FEATURE.test(said)) {
      if (!/^prod/.test(said)) found.guests.push(part.replace(/^[^\p{L}\p{N}]*(feat\.?|ft\.?|featuring|with|w\/)\s*/iu, ""));
      return true;
    }
    if (SAME_RECORDING.test(said)) return true;
    const version = VERSIONS.find(([, pattern]) => pattern.test(said));
    if (version) {
      const [name, pattern] = version;
      const own = said.split(" ").filter((word) => !COMMON.has(word) && word.replace(pattern, "") !== "");
      found.versions[name] = [...new Set([...(found.versions[name] || []), ...own])];
      return true;
    }
    if (!FROM_A_FILM.test(said)) return false;
    found.film = true;
    return true;
  };
  const read = (part) => {
    if (!understood(part)) found.extra.push(words(withoutMarks(part)));
  };
  const readInside = (piece) => {
    for (const [, index] of piece.matchAll(MARKS)) {
      readInside(parts[index]);
      read(parts[index]);
    }
  };
  const inline = (piece) => piece.replace(MARKS, (_, index) => ` ${parts[index]} `);

  let [base, ...after] = text.split(/\s+-\s+/);
  if (!words(withoutMarks(base))) base = inline(base);  // the whole title is in brackets
  const opening = /^\s*\u0000(\d+)/.exec(base);  // "(I Can't Get No) Satisfaction"
  if (opening && !SAME_RECORDING.test(words(parts[opening[1]]))) base = base.replace(opening[0], ` ${parts[opening[1]]} `);
  readInside(base);
  for (const piece of after) {
    readInside(piece);
    read(piece);
  }
  base = withoutMarks(base);
  const guest = /\s(feat\.?|ft\.?|featuring)\s+(.+)$/i.exec(base);
  if (guest) {
    found.guests.push(guest[2]);
    base = base.slice(0, guest.index);
  }
  found.core = words(base);
  found.extra = found.extra.filter(Boolean);
  return found;
}

// "Song + Artist" and "Song x Artist", with an artist the service credits, written as a guest.
export function withGuest(title, artists) {
  const joined = /^(.*\S)\s+(?:\+|x|&|with)\s+(.+)$/i.exec(title);
  const inBrackets = joined && /[([][^)\]]*$/.test(joined[1]);  // "(feat. A & B)" already says it
  return joined && !inBrackets && artists.slice(1).some((artist) => squeezed(artist) === squeezed(joined[2]))
    ? `${joined[1]} (feat. ${joined[2]})` : title;
}

// "A, B & C feat. D" as the words of each name.
export const namesIn = (credit) => String(credit || "")
  .split(/\s*[,;/&+]\s*|\s+(?:x|and|feat\.?|ft\.?|featuring|with|vs\.?)\s+/i)
  .map(words)
  .filter(Boolean);

// An album's name, whole then without its edition: "Faith (Deluxe Edition) - Single".
export function albumNames(album) {
  const name = String(album || "").replace(/\s+-\s+(single|ep)$/i, "");
  const bare = name.replace(/[([][^)\]]*[)\]]/g, "").replace(/\b(deluxe|expanded|anniversary|special|remastered|bonus)\b.*$/i, "");
  return [squeezed(name), squeezed(bare) || squeezed(name)];
}
