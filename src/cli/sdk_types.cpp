// The declarations that `ampify types` writes. They follow docs/extensions/api*.md. tools/test_cli.py checks
// that every member named there appears here, so the two files cannot drift apart without a failing test.

#include "internal.hpp"
#include "release_facts.hpp"

namespace ampify::cli {

static_assert(kKitApiMajor == 1, "the first line of AmpifyDeclarations names kitApi 1.x");

std::string_view AmpifyDeclarations() {
    return R"ts(// ampify.d.ts: types of the global Ampify object (extension API, kitApi 1.x).
// Follows docs/extensions/api*.md. Members marked provisional may still change.

type TooltipProps = { tooltip?: string; tooltipPlacement?: "top" | "bottom" | "left" | "right"; tooltipDelay?: number };
type UiColor = string;  // "#RRGGBB" or "#AARRGGBB"
// Any node. align on a text is its text alignment (left, center, right).
type PlaceProps = {
  opacity?: number;     // 0 to 1
  scale?: number;       // around the centre
  transition?: string;  // "opacity 400ms", "all 300ms", "opacity 400ms, scale 300ms", "none"
  align?: "start" | "center" | "end" | "stretch";
  valign?: "start" | "center" | "end" | "stretch";
  grow?: boolean;       // takes the remaining space of a row or stack
  enter?: string;       // since 2.0.0: "rise 300ms 60ms", "fade", "grow-up", "grow-right": move, duration, delay
  span?: number;        // since 2.0.0, in a grid: 1 to 12 columns and rows
  inert?: boolean;      // with everything under it: no clicks, no hover, no keyboard focus (still drawn)
};
// stack, row, layer and card (image: cornerRadius, width, height).
type BoxProps = {
  background?: string;  // "#RRGGBB", "#AARRGGBB", "acrylic", or "acrylic(#AARRGGBB, 0.6)": tint, tint opacity
  padding?: number | string;                  // or "top,right,bottom,left"
  cornerRadius?: number;
  width?: number;
  height?: number;
  minWidth?: number;
  maxWidth?: number;
  ratio?: number;       // since 2.0.0: width over height, kept at any width
};
type TextStyleProps = { size?: number; weight?: number; color?: UiColor; wrap?: boolean; maxLines?: number };
type UiNode = TooltipProps & Omit<PlaceProps, "align"> & BoxProps & Omit<TextStyleProps, "size"> & {
  type: "stack" | "row" | "list" | "layer" | "card" | "text" | "button" | "toggle" | "slider" | "textfield" | "image" | "icon" | "dropdown" | "option" | "lyrics" | "grid" | "tabs" | "tab" | "menu" | "item" | "progress" | "checkbox" | "divider" | "spinner";
  columns?: number;                       // grid: 1 to 12
  minColumn?: number;                     // grid, since 2.0.0: fewer columns in a width that makes one narrower
  maxRows?: number;                       // grid, since 2.0.0: what goes past them is not shown
  selected?: boolean;                     // tab: the one that is on
  align?: "start" | "center" | "end" | "stretch" | "left" | "right";
  size?: number;                          // text: 8 to 120 px; icon: its size
  fit?: "cover" | "contain" | "fill";     // image
  placeholder?: string;                   // lyrics: shown while the song has none
  children?: UiNode[];
  onClick?: number;   // callback number (button, card, image, icon)
  max?: number;       // progress: the value of a full bar, 100 by default
  onChange?: number;  // callback number (toggle, checkbox, slider, textfield, dropdown)
  [prop: string]: unknown;
};
// active: a top bar, play bar or sidebar entry that starts on, drawn in the accent colour (Ampify.ui.setActive changes it)
type UiButton = { label: string; icon?: string; onClick: () => void; active?: boolean; disabled?: boolean };
// A context entry gets the item's name and, when Apple Music's data has it, its kind and identifiers (a song of the library often has no id)
type MenuTarget = { title?: string; item?: { kind: string; id?: string; canonicalId?: string } };
// The kinds of item Apple Music's data gives a context menu; `kinds` keeps an entry to the menus of some of them
type MenuItemKind = "song" | "album" | "artist" | "composer" | "genre" | "playlist" | "station" | "video" | "concert" | "container";
type MenuEntry = { label: string; icon?: string; onClick: (target: MenuTarget) => void; disabled?: boolean; kinds?: MenuItemKind[] };
// A menu entry, or a submenu: `items` holds entries (one level, 20 at most) and the entry has no onClick of its own
type MenuItem = MenuEntry | { label: string; icon?: string; items: MenuEntry[]; disabled?: boolean; kinds?: MenuItemKind[] };
type PlayerState = {
  playing: boolean;
  positionMs: number;
  durationMs: number;
  track: {
    id: string;
    title: string;
    artist: string;
    album: string;
    variantId: string;
    atmos: boolean;
    lossless: boolean;
    sampleRate: number;  // Hz, 0 when unknown
    catalogId: string;   // Apple's catalog id, "" for a song outside the catalog
    contentRating: "explicit" | "clean" | "";
    bitDepth: number;    // 0 when unknown
    queueItemId: string;  // Apple's queue entry, "" when the source does not give it
    artwork: string;       // https address of the cover (about 1000 px), "" when unknown
    artworkColor: string;  // dominant colour of the cover, "#RRGGBB", "" when unknown
  } | null;
  source: "apple" | "smtc" | "";  // "": unknown state (no source answered)
  interfaceStalledMs: number;  // how long Apple Music's window has not answered, 0 when it answers (position stands still)
};
type PlayerEvent = "trackchange" | "statechange" | "lyricschange" | "progress" | "songchange" | "onplaypause" | "onprogress";
type PictureItem = { x?: number; y?: number; width: number } & (
  | { box: string; height: number; cornerRadius?: number }
  | { image: string; height: number; cornerRadius?: number }
  | { text: string; size?: number; weight?: number; spacing?: number; color?: string; align?: "left" | "center" | "right"; maxLines?: number });
type LyricWord = { start: number; end: number; text: string };
type LyricLine = { start?: number; end?: number; text: string; words: LyricWord[] };  // no start/end unless synced
type Lyrics = {
  source: "apple";
  synced: boolean;  // false: plain text lines, without times
  language: string;
  lines: LyricLine[];
  text: string;
};
type QueueItem = {
  id: string;  // the entry, what queue.remove() takes
  title: string;
  artist: string;
  album: string;
  durationMs: number;
  section: "history" | "current" | "next-added" | "next" | "autoplay" | "unknown";
  catalogId: string;  // the song's Apple Music catalog id, "" for an imported file
  libraryId: string;  // its persistentId in the library, "" when it is not there
  artwork: string;    // an image node's src: an https address, "artwork:<id>" (Apple's loader), or ""
};
type QueueState = { available: boolean; complete: boolean; source: string; reason: string; items: QueueItem[] };
type AudioFrame = { bands: number[]; rms: number; peak: number; time: number };
type Loudness = { momentary: number | null; shortTerm: number | null };
type AudioAnalysis = {
  tempo: number | null;
  confidence: number;
  loudness: Loudness;
  rms: number | null;
  peak: number | null;
  bands: number[];
  frequencies: number[];
};
type SingMode = "off" | "light" | "studio";
// Studio's voice model: standard (UVR's Voc_FT), or precise (Kim's Mel-Band RoFormer: better, heavier)
type SingModel = "standard" | "precise";
// What runs Studio's model: auto takes the fastest one already on the PC; cuda and tensorrt need an NVIDIA card
type SingEngine = "auto" | "directml" | "cuda" | "tensorrt";
// available: whether Studio can run on this PC, null until known. mode, voice, model and engine: what was asked last.
// installed and downloadSize: of the model asked. running: the engine that runs it (null when none does), windowMs: its
// time for a window.
// engineNote: why the engine asked does not run. nvidia: whether the PC has an NVIDIA card, null until known.
type SingState = {
  available: boolean | null;
  mode: SingMode;
  voice: number;
  music: number;
  model: SingModel;
  engine: SingEngine;
  phase: "off" | "downloading" | "loading" | "buffering" | "on" | "failed";
  progress: number;
  delay: number;
  reason: "none" | "no-graphics-card" | "download-failed" | "model-failed" | "dolby-atmos" | "too-slow" | "sample-rate";
  installed: boolean | null;
  downloadSize: number;
  running: "directml" | "cuda" | "tensorrt" | null;
  windowMs: number;
  engineNote: "none" | "download-failed" | "load-failed";
  nvidia: boolean | null;
};
type EqBand = { frequency: number; gainDb: number; q: number; type: "peaking" | "lowshelf" | "highshelf" };
// name: the song's stream address without its query, what a plan's `next` gives
type AutoMixSong = { name: string; id: string | null; storefront: string | null; time: number; duration: number; atmos: boolean | null };
type AutoMixPhase = "idle" | "waiting" | "preparing" | "aligning" | "ready" | "taking over" | "mixing" | "recovering" |
  "done" | "failed";
type AutoMixState = {
  available: boolean;
  playing: boolean;
  current: AutoMixSong | null;
  next: AutoMixSong | null;
  mix: { phase: AutoMixPhase; next: string | null; reason: string | null; stepErrorDb: number | null; seeks: number };
  // what a plan may ask for beyond volumes, bass and speed; none before Ampify 1.5.5
  features?: ("cut" | "filter" | "echo" | "loop" | "crossover" | "gate" | "roll" | "atmos" | "voice-out" | "reverb" | "curves" | "glide" | "echo-fade" |
              "remix")[];
};
// keys: [time in the current song, its volume, the next song's volume], from [t, 1, 0] to [t2, 0, 1], or the same
// with the bass of each song (1 kept, 0 taken away), then how far each is filtered (0 not at all), then the current
// song's low-pass and the next song's high-pass (crossover); two keys at the same time are a cut. rate: the current
// song's speed in the mix, reached from rateFrom. echo: the current song from `from` to `to` also into an echo,
// `delay` seconds apart, coming back at `level`; when it `rises`, fed from nothing at `from` to all at `to`; `lowPass` its
// only filter, in hertz; heard more and more over `grow`, gone over `fade`. loop: its `length` seconds at `from` over and over, rolled shorter
// at each of `rolls`. gate: the next song in stabs from each of `beats`. voiceOut: the current song's voice turned
// down from `from` to `to`, to `keep` of it. reverb: the current song sent into a reverb, from none at `from` to
// `send` of it at `to` and on, until it is gone. glideTo: both songs change speed, the current one from its own to
// `rate` of it and the next one from 1 / rate to its own, from the first key to `glideTo`. curves: lines instead of the
// keys' volumes, and low-passes and high-passes in hertz (10 to 20000), each point's power shaping the way to the next.
// remix: effects on each song from their `from` to the end of the mix (the repeater to its `to`), in beats of `tempo`
// counted from the first key.
type AutoMixCurve = ([number, number] | [number, number, number])[];
type AutoMixEffects = {
  filters?: { from: number; type: "high" | "low"; hertz: AutoMixCurve; resonance?: AutoMixCurve }[];
  repeater?: { from: number; to: number; beats: [number, number][] };
  gate?: { from: number; beats: number; depth: AutoMixCurve };
  flanger?: { from: number; beats: number; feedback: number; depth: number; center: number; mix: AutoMixCurve };
  delay?: { from: number; beats: number; feedback: number; level: AutoMixCurve };
  reverb?: { from: number; seconds: number; level: number; send: AutoMixCurve };
};
type AutoMixPlan = {
  next: string;
  bStart: number;
  keys: ([number, number, number] | [number, number, number, number, number] |
         [number, number, number, number, number, number, number] |
         [number, number, number, number, number, number, number, number, number])[];
  rate?: number;
  rateFrom?: number;
  echo?: { from: number; to: number; delay: number; feedback: number; level?: number;
           rises?: boolean; lowPass?: number; grow?: [number, number]; fade?: [number, number] };
  loop?: { from: number; length: number; rolls?: [number, number][] };
  gate?: { beats: number[]; on: number; duck: number; until: number };
  voiceOut?: { from: number; to: number; keep: number };
  reverb?: { from: number; to: number; send: number };
  glideTo?: number;
  curves?: { volume?: AutoMixCurve; nextVolume?: AutoMixCurve; lowPass?: AutoMixCurve; nextLowPass?: AutoMixCurve;
             highPass?: AutoMixCurve; nextHighPass?: AutoMixCurve };
  remix?: { tempo: number; current?: AutoMixEffects; next?: AutoMixEffects };
};
type ExtractedColors = {
  PROMINENT: string;
  VIBRANT: string;
  DARK_VIBRANT: string;
  LIGHT_VIBRANT: string;
  DESATURATED: string;
  VIBRANT_NON_ALARMING: string;
  palette: { color: string; population: number }[];
};
// Where the song is between two beats: from Apple's analysis ("song"), the bass heard ("sound"), or neither
type SongBeat = {
  source: "song" | "sound" | "none";
  playing: boolean;
  positionMs: number;
  bpm: number | null;
  phase: number;  // 0 on the beat, towards 1 at the next
  confidence: number;
  barPhase: number | null;
  beat: number | null;  // in the bar, from 1
  beats: Array<{ at: number; bar: boolean }>;  // the last one and those of the next 4 s; at: ms from now
};
// at: ms from now (-5000 to 10000); scale 0.5 to 2, x and y up to 200 pixels, rotate up to 45 degrees
type ArtworkKeyframe = {
  at: number;
  scale?: number;
  x?: number;
  y?: number;
  rotate?: number;
  easing?: "linear" | "ease" | "ease-in" | "ease-out" | "ease-in-out";
};
type CatalogSong = {
  id: string; isrc: string; title: string; artist: string; album: string; durationMs: number;
  rating: "explicit" | "clean" | ""; date: string; playable: boolean; artwork: string; url: string;
  albumArtist: string; albumDate: string; compilation: boolean; single: boolean; upc: string;
};
type PlaylistTrack = {
  entry: string;  // its place in the playlist, for add, move and remove
  persistentId: string; catalogId: string; title: string; artist: string; album: string; durationMs: number;
};
type SpotifyTrack = { uri: string; title: string; artists: string[]; album: string; durationMs: number; explicit: boolean };
type SongTwin = { id: string; title: string; artist: string; album: string; rating: "explicit" | "clean" };
type Mood = "happy" | "calm" | "sad" | "tense";
type SongParts<T> = { beginning: T; main: T; ending: T };
type SongAnalysis = {
  bpm?: SongParts<number> & { percentDeviation: number };
  key?: SongParts<{ tonic: string; mode: "major" | "minor" }>;
  loudness?: SongParts<{ value: number; peak: number; range: number }>;
  energy?: SongParts<number>;
  valence?: SongParts<number>;
  danceability?: SongParts<number>;
  acousticness?: SongParts<number>;
  melodicness?: SongParts<number>;
  beats?: { beatsInMilliseconds: number[]; barsInMilliseconds: number[] };
  vocalActivity?: { startInMilliseconds: number; endInMilliseconds: number; strength: string }[];
  mood: Mood | null;
};
type FontRole = { family: string; weight: number; size: number; fromTheme: boolean };

// 5.9: Ampify.React, Ampify.ReactDOM, Ampify.hooks and Ampify.components.
type AmpifyElement = { readonly type: unknown; readonly key: string | null; readonly props: Readonly<Record<string, unknown>> };
type AmpifyNode = AmpifyElement | string | number | boolean | null | undefined | AmpifyNode[];
type AmpifyComponent<P = Record<string, unknown>> = (props: P & { children?: AmpifyNode }) => AmpifyNode;
type AmpifyContext<T> = { readonly defaultValue: T; readonly Provider: object; readonly Consumer: object };
type AmpifyTarget = string | { panel: string } | { page: string } | { popup: string | true } | { fullscreen: true };
type AmpifyRoot = { render(element: AmpifyNode): null; unmount(): boolean };
type ClickEvent = { type: "click"; id: number };
type ChangeEvent = { type: "change"; id: number; value: unknown; target: { value: unknown; checked: boolean } };
type SetState<T> = (value: T | ((previous: T) => T)) => void;
type Deps = readonly unknown[];
type AmpifyHooks = {
  useState<T>(initial: T | (() => T)): [T, SetState<T>];
  useReducer<S, A>(reducer: (state: S, action: A) => S, initial: S, init?: (arg: S) => S): [S, (action: A) => void];
  useEffect(effect: () => void | (() => void), deps?: Deps): void;
  useLayoutEffect(effect: () => void | (() => void), deps?: Deps): void;
  useRef<T>(initial: T): { current: T };
  useMemo<T>(compute: () => T, deps?: Deps): T;
  useCallback<F extends (...args: never[]) => unknown>(fn: F, deps?: Deps): F;
  useContext<T>(context: AmpifyContext<T>): T;
};
type CreateElement = (type: string | symbol | object | AmpifyComponent<never>, props?: Record<string, unknown> | null,
                      ...children: AmpifyNode[]) => AmpifyElement;
type ButtonProps = TooltipProps & PlaceProps & { label?: string; icon?: string; disabled?: boolean; variant?: "primary" | "secondary" | "tertiary"; onClick?: (event: ClickEvent) => void };
type ToggleProps = TooltipProps & { label?: string; value?: boolean; checked?: boolean; disabled?: boolean; onChange?: (checked: boolean, event: ChangeEvent) => void };
type SliderProps = TooltipProps & { label?: string; min?: number; max?: number; step?: number; value?: number; unit?: string; disabled?: boolean; onChange?: (value: number, event: ChangeEvent) => void };
type TextFieldProps = TooltipProps & { label?: string; value?: string; placeholder?: string; disabled?: boolean; onChange?: (text: string, event: ChangeEvent) => void };
type DropdownProps = TooltipProps & { label?: string; value?: string; options?: (string | { value: string; label?: string })[]; disabled?: boolean; onChange?: (value: string, event: ChangeEvent) => void };
type GridProps = TooltipProps & { columns?: number; gap?: number; minColumn?: number; maxRows?: number };
type TabsProps = TooltipProps & { value?: string; options?: (string | { value: string; label?: string })[]; onChange?: (value: string, event: ChangeEvent) => void };
type MenuProps = TooltipProps & { label?: string; disabled?: boolean; items?: { label: string; disabled?: boolean; onClick?: (event: ClickEvent) => void }[] };
// Spicetify's ConfirmDialog, rendered into a popup; the defaults are Ampify's "Confirm" and "Cancel"
type ConfirmDialogProps = { isOpen: boolean; titleText?: string; descriptionText?: string; confirmText?: string;
  cancelText?: string; onConfirm?: () => void; onClose?: () => void };
type CardProps = TooltipProps & PlaceProps & BoxProps & { title?: string; subtitle?: string; onClick?: (event: ClickEvent) => void };
type TextProps = TooltipProps & Omit<PlaceProps, "align"> & TextStyleProps & {
  text?: string;
  variant?: "title" | "subtitle" | "body" | "caption";
  align?: "left" | "center" | "right";
};
type TooltipWrapperProps = { label?: string; content?: string; placement?: "top" | "bottom" | "left" | "right"; delay?: number; showDelay?: number };
type DiscordActivity = {
  clientId: string; type?: "playing" | "listening" | "watching" | "competing";
  statusDisplay?: "name" | "state" | "details"; details?: string; state?: string;
  largeImage?: string; largeText?: string; smallImage?: string; smallText?: string;
  detailsUrl?: string; stateUrl?: string; largeUrl?: string; smallUrl?: string;
  buttons?: { label: string; url: string }[]; startMs?: number; endMs?: number;
};
type FormFile = { filename: string; type?: string; base64: string };
// binary: the answer's text holds one character per byte, 0 to 255
type HttpOptions = { headers?: Record<string, string>; binary?: boolean };
// location: where a redirect to another host leads, with status 0
type HttpAnswer = { status: number; text: string; location?: string };
type MidiEvent = { type: "note" | "noteoff" | "cc"; channel: number; number: number; value: number };
// Dates are Unix times in milliseconds, 0 when unknown or never; durationMs is 0 when unknown.
type LibraryTrack = {
  persistentId: string;  // 16 hexadecimal digits
  catalogId: string;  // "" for a song that is not from the catalog. Since 2.1.0
  title: string;
  artist: string;
  album: string;
  albumArtist: string;  // "" when unknown, as genre and composer
  genre: string;
  composer: string;
  year: number;  // 0 when unknown
  playCount: number;
  skipCount: number;
  lastPlayed: number;
  dateAdded: number;
  durationMs: number;
};

declare const Ampify: {
  // 5.1 Base [stable]
  readonly version: string;
  readonly kitApi: string;
  readonly process: "ui" | "engine";
  readonly locale: string;
  readonly storefront: string;  // the Apple Music store of the user's country, such as "ph"
  readonly appVersion: string;  // Apple Music's version, "" when unknown
  activeTheme(): string | null;  // the id of the theme in use, null for none
  log(message: string): void;
  onStop(fn: () => void): void;

  // 5.2 Settings and storage [stable]
  config: {
    get<T = unknown>(key: string, fallback?: T): T;
    set(key: string, value: unknown): void;
  };
  storage: {
    get<T = unknown>(key: string, fallback?: T): T;
    set(key: string, value: unknown): void;
    remove(key: string): void;
    clear(): void;
  };
  cache: {
    get<T = unknown>(key: string, fallback?: T): T;
    set(key: string, value: unknown): boolean;  // false when it could not be kept
    remove(key: string): void;
  };

  // 5.3 Player [preview]
  player: {
    state(): PlayerState;
    // songchange, onplaypause and onprogress are Spicetify's names for trackchange, statechange and progress.
    on(event: PlayerEvent, fn: (state: PlayerState) => void): void;
    off(event: PlayerEvent, fn: (state: PlayerState) => void): void;  // removes a listener added with on
    lyrics(): Lyrics | null;  // Apple Music's own lyrics of the song playing, null when it has none (yet)
    artwork(): Promise<{ type: string; base64: string } | null>;  // the cover Windows shows, files of one's own included
    play(): boolean;
    pause(): boolean;
    next(): boolean;
    previous(): boolean;
    seek(ms: number): boolean;
    toggle(): boolean;
    shuffle(): boolean | null;  // Apple's shuffle button, in the interface process; null when it is not known
    repeat(): "off" | "all" | "one" | null;
    setShuffle(on: boolean): boolean;  // true once the player is in that state
    toggleShuffle(): boolean;
    setRepeat(mode: "off" | "all" | "one"): boolean;
    toggleRepeat(): boolean;  // off, all, one, off...
    setVolume(volume: number): boolean;  // Apple's player volume, 0 to 1, once a song has started; moves Apple's slider from "ui"
    // Apple's player speed, 0.5 to 2, kept across pauses and songs; preservesPitch: false lets the pitch follow it
    setRate(rate: number, options?: { preservesPitch?: boolean }): boolean;
    rate(): number;                  // the speed in effect, 1 until one is set
    preservesPitch(): boolean;       // whether the pitch stays at that speed (true until asked otherwise)
    skipForward(ms?: number): boolean;  // 15 s by default, within the song
    skipBack(ms?: number): boolean;
    progress(): number;  // 0 to 1; 0 while the length is unknown
    formatTime(ms: number): string;  // "3:07", "1:02:05"
    muted(): boolean | null;  // Apple's slider at its bottom; null while the volume is unknown
    setMute(on: boolean): boolean;  // unmuting puts back the level the element muted from
    toggleMute(): boolean;
    increaseVolume(step?: number): boolean;  // a share of Apple's slider, 0.1 by default
    decreaseVolume(step?: number): boolean;
    queue: {
      list(): QueueState;
      add(catalogId: string | number, options?: { position?: "next" | "last"; library?: boolean }): boolean;  // library: a libraryId; false before Apple Music 1.1795
      remove(itemId: string | number): boolean;
      move(itemId: string | number, beforeItemId: string | number): boolean;  // right before the other entry
    };
  };

  // 5.4 Sound [preview]
  audio: {
    setGainDb(db: number): number;
    onFrame(fn: (frame: AudioFrame) => void): boolean;
    analyze(): AudioAnalysis;
    loudness(): Loudness;
    volume(): number | null;
    // permission audio.sing; voice is the share of the singer's voice kept, music that of the rest, 0 to 1
    sing: {
      set(options: { mode: SingMode; voice?: number; music?: number; model?: SingModel; engine?: SingEngine }): boolean;
      state(): SingState;
      onChange(fn: (state: SingState) => void): () => void;
    };
    eq: {
      setBand(index: number, gainDb: number): boolean;
      preset(name: string): boolean;
      reset(): boolean;
      bands(): EqBand[];
      presets(): string[];
    };
  };

  // 5.4 AutoMix [preview], permission audio.mix, audio process only
  automix: {
    state(): AutoMixState;
    schedule(plan: AutoMixPlan): { ok: true } | { ok: false; reason: string };
    cancel(reason?: string): void;
    // stereo versions asked for, so that songs with a Dolby Atmos version mix too; false where there is no player
    preferStereo(want: boolean): boolean;
  };

  // 5.5 Interface [preview]
  ui: {
    topbar: { addButton(button: UiButton): number; remove(id: number): boolean };  // the id setLabel and setActive take
    // mark: a stretch of the progress line for a button it added, as parts of the song (0 to 1); no `to` marks the
    // start alone, no `from` clears it. readout: the time under the pointer on the line, for a span `totalMs` long
    // (0 or nothing takes it away). onHover: where the pointer is on the line (0 to 1), null once it leaves; it returns
    // the function that stops listening. beside: "volume" puts the button right after Apple Music's volume button;
    // player: true shows it in Apple's full-screen player too, before its lyrics button.
    playbar: {
      addButton(button: UiButton & { beside?: "volume"; player?: boolean }): number; remove(id: number): boolean; mark(id: number, from?: number, to?: number): boolean;
      readout(totalMs?: number): void; onHover(fn: (part: number | null) => void): () => void;
      audioBadge(badge: { label: string; icon?: string } | null): void;  // Apple's Lossless badge: its words, an icon after its mark
    };
    sidebar: { addItem(item: UiButton): number; remove(id: number): boolean };  // on while its own page is open, or after setActive
    menu: { addItem(where: "context" | "app", item: MenuItem): number; remove(id: number): boolean };
    // show: a named popup (lowercase letters, digits, dashes), changed in place when shown again; close closes it
    popup: { open(view: UiNode): void; show(name: string, view: UiNode): void; close(name: string): void };
    // permission ui.fullscreen; onClose runs when the user closes it or another element takes the screen
    fullscreen: { open(view: UiNode): void; close(): void; onClose(fn: () => void): () => void };
    // permission ui.fullscreen; Apple Music's own full-screen player, laid over the window
    applePlayer: { open(): void };
    // permission ui.fullscreen; Apple Music's own mini player, and what the element asks of its window (null: nothing);
    // motion: the address of an animated cover's MP4 file on https://mvod.itunes.apple.com/
    miniPlayer: {
      open(): void; close(): void; toggle(): void;
      set(options: { opacity?: number; favorite?: boolean; motion?: string | null } | null): void;
    };
    /** The album's animated cover (one of Apple's motion artwork MP4 files) over the artwork of the places asked;
        always: also while Windows' animation effects are off. */
    animatedCover: {
      set(options: { video?: string | null; playbar?: boolean; fullscreen?: boolean; mini?: boolean; panel?: boolean; always?: boolean } | null): void;
    };
    panel: { register(id: string, view: UiNode): void; remove(id: string): boolean; onClose(id: string, fn: () => void): () => void };
    title: { set(text: string): void; get(): string; reset(): void };
    /** A new label for a top bar or play bar button this element added: its text without an icon, its tooltip with one. */
    setLabel(id: number, label: string): boolean;
    /** Switches a top bar or play bar button this element added on or off: on, it takes the accent colour. */
    setActive(id: number, on: boolean): boolean;
    /** Greys a top bar or play bar button, or a menu entry, this element added: it ignores clicks. */
    setDisabled(id: number, disabled: boolean): boolean;
    page: { register(path: string, view: UiNode): void };
    navigate(path: string): void;
    /**
     * Permission player.read, interface process: Apple Music goes to the album page or the artist page of the song
     * playing, or scrolls the list on screen (a playlist, an album) to its row. Throws a RangeError for another
     * target; true once asked (the audio process has no window: nothing happens there).
     */
    goTo(target: "album" | "artist" | "song"): boolean;
  };

  // 5.6 Services [provisional]
  notify(options: { title: string; text: string }): void;
  // normalize: the shortcut as Ampify writes it ("Ctrl+Alt+L"), null when it is not one
  keyboard: { bind(shortcut: string, fn: () => void): string; unbind(shortcut: string): boolean; normalize(shortcut: string): string | null };
  // Since 2.0.0: an image drawn from a description, in pixels. copy: permission clipboard.write; save: permission
  // fs.output, a .png in your output folder, shown in Explorer. An image is an artwork address of Apple Music.
  picture: {
    draw(description: { width: number; height: number; background: string; items: PictureItem[] }):
      Promise<{ src: string; copy(): boolean; save(name: string): boolean }>;
  };
  // copy: permission clipboard.write; paste: permission clipboard.read, null when the clipboard holds no text
  clipboard: { copy(text: string): boolean; paste(): string | null };
  http: {
    get(url: string, options?: HttpOptions): Promise<HttpAnswer>;
    post(url: string, body?: string | object, options?: HttpOptions): Promise<HttpAnswer>;
    put(url: string, body?: string | object, options?: { headers?: Record<string, string> }): Promise<HttpAnswer>;
    patch(url: string, body?: string | object, options?: { headers?: Record<string, string> }): Promise<HttpAnswer>;
    del(url: string, options?: { headers?: Record<string, string> }): Promise<HttpAnswer>;
    postForm(url: string, fields: Record<string, string | FormFile>): Promise<HttpAnswer>;
    // An MP4 of a declared host as a looping GIF, made on the PC: a file for postForm.
    gifFromVideo(url: string, options?: { side?: number; fps?: number; seconds?: number }): Promise<{ type: "image/gif"; base64: string }>;
    // The same as a WebP: lighter, in full colour, at the video's own pace unless fps is lower. quality: 0 to 100.
    webpFromVideo(url: string, options?: { side?: number; fps?: number; seconds?: number; quality?: number }): Promise<{ type: "image/webp"; base64: string }>;
    open(url: string): boolean;  // opens the page in the browser; false within 10 seconds of the previous page
  };
  crypto: { md5(text: string): string };
  i18n: {
    readonly language: string;
    define(messages: Record<string, Record<string, string>>): void;
    t(key: string, vars?: Record<string, unknown>): string;
    number(value: number): string;        // "11,974", as the display language writes it
    date(time: number | Date): string;    // "Dec 25, 2026"
    time(time: number | Date): string;    // "2:05 PM", as this PC's clock
  };

  // 5.7 Local services [provisional]: false when the setting of the service is 0
  discord: {
    setActivity(activity: DiscordActivity): boolean;
    clear(): void;
  };
  tray: {
    setMenu(items: Array<{ label: string; onClick: () => void; checked?: boolean; enabled?: boolean } | "-">): boolean;
    onClick(fn: () => void): boolean;
  };
  midi: {
    on(binding: string, fn: (event: MidiEvent) => void): boolean;
    devices(): string[];
  };
  remote: { setState(state: Record<string, unknown>): boolean };
  // A HomePod or Apple TV of the local network (permission airplay.control)
  airplay: {
    scan(): Array<{ id: string; name: string; kind: "homepod" | "appletv" | "other"; model: string; canControl: boolean;
                    needsPin: boolean; paired: boolean }>;
    pair(deviceId: string, pin?: string): boolean;
    connect(deviceId: string): boolean;
    disconnect(): void;
    nowPlaying(): { title: string; artist: string; album: string; state: string; positionMs: number; durationMs: number;
                    volume: number | null } | null;
    play(): boolean;
    pause(): boolean;
    playPause(): boolean;
    next(): boolean;
    previous(): boolean;
    setVolume(percent: number): boolean;
    on(type: "devices" | "pairing" | "connection" | "nowPlaying", fn: (event: Record<string, unknown>) => void): () => void;
  };
  fs: {
    writeText(name: string, text: string): boolean;
    // Permission fs.open: the text of a file the user picks, null when they pick nothing. types: without a dot. Since 2.1.0
    openText(options?: { types?: string[] }): Promise<{ name: string; text: string } | null>;
  };
  // The Spotify app of this PC (permission spotify.control). null and false: it did not answer. Since 2.1.0
  spotify: {
    state(): Promise<{ running: boolean; signedIn: boolean; premium: boolean; elsewhere: boolean }>;
    current(): Promise<{ uri: string; playing: boolean } | null>;
    search(words: string): Promise<SpotifyTrack[] | null>;
    play(uri: string): Promise<boolean>;
    pause(): Promise<boolean>;
    resume(): Promise<boolean>;
    seek(ms: number): Promise<boolean>;
    mute(muted: boolean): Promise<boolean>;  // waits until Spotify has a sound in Windows' volume mixer
  };
  uri: {
    parse(text: string): unknown;
    build(parts: unknown): string;
    // A link, or what parse gave
    isSong(link: unknown): boolean;  // a song link, or an album link naming one of its songs (?i=)
    isAlbum(link: unknown): boolean;
    isPlaylist(link: unknown): boolean;
    isArtist(link: unknown): boolean;
    isStation(link: unknown): boolean;
  };
  icons: { get(name: string): string; names(): string[] };
  color: {
    extract(pixels: ArrayLike<number> | ArrayBuffer, width: number, height: number): ExtractedColors;
    fromArtwork(url: string): Promise<ExtractedColors>;  // an artwork address of Apple Music, such as track.artwork
    playing(): Promise<ExtractedColors | null>;           // the cover playing now (permission player.read)
  };
  // Apple's audio analysis of catalog songs (permission player.read): Apple's own attributes, plus Ampify's mood.
  music: {
    analysis(catalogIds: string | string[], options?: { storefront?: string }): Promise<Record<string, SongAnalysis>>;
    // The same song in Apple's other version, null when there is none. Since 1.8.8
    twin(catalogId: string, rating?: "explicit" | "clean", options?: { storefront?: string }): Promise<SongTwin | null>;
    // Since 2.0.0: the page and the artwork of a name, null when Apple has nothing called that
    find(wanted: { kind: "artist" | "album" | "song"; name: string; artist?: string }, options?: { size?: number; storefront?: string }):
      Promise<{ id: string; name: string; artist: string; url: string; artwork: string; color: string } | null>;
    // Since 2.1.0: songs by their codes, 25 isrc, 100 ids or 25 upc at most; what Apple does not know is missing
    songs(codes: { isrc: string | string[] } | { ids: string | string[] } | { upc: string | string[] }, options?: { size?: number; storefront?: string }):
      Promise<CatalogSong[]>;
    // Since 2.1.0; while Apple takes no search, it rejects with an error whose waitMs says how long
    search(words: string, options?: { size?: number; storefront?: string }): Promise<CatalogSong[]>;
    mood(analysis: SongAnalysis | null, part?: "beginning" | "main" | "ending"): Mood | null;
    // Since 1.8.8; with audio.analyze it also listens to the sound. source: that reading alone, "none" without it
    beat(options?: { source?: "song" | "sound" }): SongBeat;
  };
  // Moves the `content: artwork` layers of a theme's ::before; for the script of a theme only. Since 1.8.8
  artwork: {
    play(keyframes: ArtworkKeyframe[]): boolean;  // true when the theme has a layer to move
    rest(): void;
  };
  fonts: {
    roles(): Record<string, FontRole>;
    style(name: string): (FontRole & { role: string }) | null;  // "text" is another name for "body"
  };
  lyrics: { current(): Promise<Lyrics | null> };  // Ampify.player.lyrics() as a promise
  // permission library.read; rejects when Apple Music's library file cannot be read
  library: {
    tracks(): Promise<LibraryTrack[]>;
    artwork(persistentId: string): Promise<string>;  // an image node's src, or ""; player.read is enough
  };
  // Reading: permission library.read. Making, and changing those the element made: library.write. Since 2.1.0
  playlists: {
    list(): Promise<{ id: string; name: string; count: number; mine: boolean }[]>;
    tracks(id: string): Promise<PlaylistTrack[] | null>;
    open(id: string): void;
    create(details: { name: string; description?: string; cover: string }): Promise<string>;  // the new playlist's id
    edit(id: string, details: { name?: string; description?: string }): Promise<void>;
    add(id: string, catalogIds: string | string[], options?: { before?: string }): Promise<void>;
    move(id: string, entries: string | string[], options: { before: string }): Promise<void>;
    remove(id: string, entries: string | string[]): Promise<void>;
  };

  // 5.8 Link between an app and its extension [provisional]
  link: {
    post(message: unknown): boolean;
    on(fn: (message: any) => void): () => void;
    connected(): boolean;
  };

  // 5.9 React, components and ready [provisional]
  readonly ready: Promise<void>;  // Ampify.ready.then(fn): fn runs when the kernel has started the element
  React: AmpifyHooks & {
    createElement: CreateElement;
    h: CreateElement;
    readonly Fragment: symbol;
    isValidElement(value: unknown): value is AmpifyElement;
    cloneElement(element: AmpifyElement, props?: Record<string, unknown> | null, ...children: AmpifyNode[]): AmpifyElement;
    Children: {
      toArray(children: AmpifyNode): AmpifyNode[];
      map<T>(children: AmpifyNode, fn: (child: AmpifyNode, index: number) => T): T[];
      forEach(children: AmpifyNode, fn: (child: AmpifyNode, index: number) => void): void;
      count(children: AmpifyNode): number;
      only(children: AmpifyNode): AmpifyElement;
    };
    createContext<T>(defaultValue: T): AmpifyContext<T>;
    memo<C>(component: C): C;
  };
  ReactDOM: {
    render(element: AmpifyNode, target: AmpifyTarget): null;
    createRoot(target: AmpifyTarget): AmpifyRoot;
    unmountComponentAtNode(target: AmpifyTarget): boolean;
  };
  hooks: AmpifyHooks & { usePlayer(): PlayerState; useArtworkColor(): ExtractedColors | null };
  components: {
    Button: AmpifyComponent<ButtonProps>;
    ButtonPrimary: AmpifyComponent<ButtonProps>;
    ButtonSecondary: AmpifyComponent<ButtonProps>;
    ButtonTertiary: AmpifyComponent<ButtonProps>;
    Toggle: AmpifyComponent<ToggleProps>;
    Checkbox: AmpifyComponent<ToggleProps>;
    Slider: AmpifyComponent<SliderProps>;
    ProgressBar: AmpifyComponent<TooltipProps & { value?: number; max?: number; label?: string }>;
    Divider: AmpifyComponent;
    Spinner: AmpifyComponent<TooltipProps & { size?: number; label?: string }>;
    TextField: AmpifyComponent<TextFieldProps>;
    Dropdown: AmpifyComponent<DropdownProps>;
    Grid: AmpifyComponent<GridProps>;
    Tabs: AmpifyComponent<TabsProps>;
    Menu: AmpifyComponent<MenuProps>;
    Card: AmpifyComponent<CardProps>;
    List: AmpifyComponent;
    Text: AmpifyComponent<TextProps>;
    TextComponent: AmpifyComponent<TextProps>;
    Tooltip: AmpifyComponent<TooltipWrapperProps>;
    TooltipWrapper: AmpifyComponent<TooltipWrapperProps>;
    ConfirmDialog: AmpifyComponent<ConfirmDialogProps>;
  };
};
)ts";
}

}  // namespace ampify::cli
