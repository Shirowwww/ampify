// Keeps Spotify on the song Apple Music plays: one listen here is one listen there, never one more. Spotify is silent only
// while it plays a song for us, and as soon as the user takes it in hand it is left alone.
import { sameSong, wordsFor } from "./match.js";

const SETTLE_MS = 1500;  // songs skipped one after the other start nothing
const FADE_MS = 600;  // what Spotify still plays after a pause
const JUMP_MS = 3000;  // further from where it should be, the user moved in the song
const LOOK_MS = 15000;
const FIRST_LOOK_MS = 2500;
const MOST_LOOKS = 5;  // at a Spotify that is slow to begin
const RETRY_MS = { closed: 30000, signedOut: 30000, elsewhere: 30000, failed: 60000 };
const TAIL_MS = 2000;  // stopped that long before its end, so that Spotify does not go on with a song of its own
const WORTH_MS = 30000;  // with less than that left, the next song is waited for
const MOST_KNOWN = 300;

const { player, spotify, storage } = Ampify;

export function follower(changed) {
  let on = false;
  let phase = "off";  // off, idle, searching, playing, missing, late, yours, free, or a key of RETRY_MS
  let ours = null;  // what Spotify plays for us: { id, uri, durationMs, at, since }
  let sounding = false;
  let taking = false;  // the user has just asked: what Spotify plays now gives way
  let silent = storage.get("silent", false);
  let busy = false;
  let again = false;
  let waiting = null;
  let looking = null;
  let ending = null;
  const known = new Map();  // a song of Apple's → one of Spotify's, or null

  const tell = (next) => {
    if (next === phase) return;
    phase = next;
    changed();
  };
  const after = (ms) => {
    clearTimeout(waiting);
    waiting = setTimeout(follow, ms);
  };

  function silence() {
    if (silent) return;
    silent = true;
    storage.set("silent", true);
    spotify.mute(true);  // not waited for: it is done once Spotify has a sound
  }
  // Windows remembers a silenced program: what is not given back now is at the next start.
  function giveSoundBack() {
    if (!silent) return;
    silent = false;
    spotify.mute(false).then((done) => done && !silent && storage.remove("silent"));
  }

  function forget() {
    clearTimeout(looking);
    clearTimeout(ending);
    ours = null;
    sounding = false;
  }
  async function stop() {
    clearTimeout(looking);
    clearTimeout(ending);
    if (sounding) {
      sounding = false;
      await spotify.pause();
      await new Promise((resolve) => setTimeout(resolve, FADE_MS));
    }
    giveSoundBack();
  }

  const placeOf = ({ at, since }) => at + (Date.now() - since) * (player.rate() || 1);
  function placedAt(positionMs) {
    ours.at = positionMs;
    ours.since = Date.now();
    clearTimeout(ending);
    ending = setTimeout(() => {
      clearTimeout(looking);
      sounding = false;
      ours.over = true;
      spotify.pause();
    }, Math.max(0, ours.durationMs - positionMs - TAIL_MS));
  }

  // Whether Spotify still plays our song. It may name it otherwise than we did: what it says first is the song's name.
  async function look() {
    const played = ours;
    const now = await spotify.current();
    if (ours !== played || !sounding) return;
    if (!now) {
      forget();
      giveSoundBack();
      tell("closed");
      return after(RETRY_MS.closed);
    }
    if (!played.seen && now.playing) [played.uri, played.seen] = [now.uri, true];
    if (!played.seen) {
      played.looks = (played.looks || 0) + 1;
      if (played.looks < MOST_LOOKS) {
        looking = setTimeout(look, FIRST_LOOK_MS);
        return;
      }
      await stop();  // pauses first: it may still be about to begin
      if (ours !== played) return;
      forget();
      return tell("yours");
    }
    if (!now.playing || now.uri !== played.uri) {
      forget();
      giveSoundBack();
      return tell("yours");
    }
    looking = setTimeout(look, LOOK_MS);
  }

  async function songFor(track, durationMs) {
    if (!known.has(track.id)) {
      const found = await spotify.search(wordsFor(track));
      if (!found) return undefined;
      if (known.size >= MOST_KNOWN) known.delete(known.keys().next().value);
      known.set(track.id, sameSong(track, durationMs, found));
    }
    return known.get(track.id);
  }

  // Something the user plays there is not to be cut short.
  async function inUse() {
    if (sounding || taking) return false;
    return Boolean((await spotify.current())?.playing);
  }

  async function begin(track, durationMs) {
    const state = await spotify.state();
    const trouble = !state.running ? "closed" : !state.signedIn ? "signedOut" : !state.premium ? "free" : state.elsewhere ? "elsewhere" : "";
    if (trouble) return trouble;
    if (await inUse()) return "yours";
    if (!known.has(track.id)) tell("searching");
    const song = await songFor(track, durationMs);
    if (song === undefined) return "failed";
    if (!song) return "missing";
    const now = player.state();
    if (!on || !now.playing || now.track?.id !== track.id) {
      again = true;
      return phase;
    }
    if (song.durationMs - now.positionMs < WORTH_MS) return "late";
    forget();
    silence();
    sounding = true;  // even when it says it failed, it may have begun
    if (!await spotify.play(song.uri)) return "failed";
    taking = false;
    ours = { id: track.id, uri: song.uri, durationMs: song.durationMs };
    await moveTo(player.state().positionMs);
    looking = setTimeout(look, FIRST_LOOK_MS);
    return "playing";
  }

  async function moveTo(positionMs) {
    if (positionMs > SETTLE_MS * 2) await spotify.seek(positionMs);
    placedAt(positionMs);
  }

  // The song Spotify has already: where it is, or after a pause. False when Spotify has another one by now.
  async function goOn(positionMs) {
    if (ours.over && positionMs > ours.durationMs - TAIL_MS - JUMP_MS) return true;  // its last seconds, here only
    if (sounding && Math.abs(positionMs - placeOf(ours)) <= JUMP_MS) return true;
    if (!sounding) {
      const now = await spotify.current();
      if (!now || now.playing || now.uri !== ours.uri) return false;
      silence();
      sounding = true;
      if (!await spotify.resume()) return false;
      ours.over = false;
      looking = setTimeout(look, FIRST_LOOK_MS);
    }
    await spotify.seek(positionMs);
    placedAt(positionMs);
    return true;
  }

  async function step() {
    const { playing, track, durationMs, positionMs } = player.state();
    if (!on || !playing || !track) {
      await stop();
      if (phase !== "yours" || !on) tell(on ? "idle" : "off");
      return;
    }
    if (phase === "yours") return;
    if (ours?.id === track.id && await goOn(positionMs)) return tell("playing");
    if (!(durationMs > 0)) return;  // said a moment later, with a statechange
    const next = await begin(track, durationMs);
    if (next !== "playing") {
      await stop();
      ours = null;
    }
    tell(next);
    if (RETRY_MS[next]) after(RETRY_MS[next]);
  }

  // One step at a time: what changes meanwhile is looked at once it is done.
  async function follow() {
    if (busy) {
      again = true;
      return;
    }
    busy = true;
    try {
      await step();
    } catch (error) {
      Ampify.log("Spotify was not followed: " + error.message);
    }
    busy = false;
    if (!again) return;
    again = false;
    after(SETTLE_MS);
  }

  giveSoundBack();
  for (const event of ["trackchange", "statechange"]) player.on(event, () => on && after(SETTLE_MS));

  return {
    phase: () => phase,
    // byHand: the user asks for it now, rather than Apple Music opening with it on.
    turn(next, byHand = true) {
      on = next;
      taking = next && byHand;
      if (on) tell("idle");
      after(0);
    },
    // After the user took Spotify in hand.
    takeBack() {
      taking = true;
      tell("idle");
      after(0);
    },
  };
}
