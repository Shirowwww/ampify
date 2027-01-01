// What to change in a playlist so that it follows its source again, without touching what the user did to it. No network, no
// state. Three lists meet here:
//   source: the tracks the service lists now, [{ key, id }]; id is the song found for it, "" without one.
//   copy:   what this app put in the playlist last time, in the source's order then, [{ key, id, entry, as }].
//   now:    what the playlist holds, [{ entry, id }].
// An entry that is not in `copy` was added by the user: it stays, after the song it follows. One that is in `copy` and no
// longer in `now` was removed by the user: it is not put back while the source still has it.

// Each track under a name of its own, since a list may hold one twice: "key", then "key 2".
function named(list) {
  const times = new Map();
  return list.map((item) => {
    const time = (times.get(item.key) || 0) + 1;
    times.set(item.key, time);
    return { ...item, slot: time === 1 ? item.key : `${item.key} ${time}` };
  });
}

// A list may hold ten thousand songs, and a call that lasts two seconds is cut: nothing here looks through a list for each song.
const push = (map, key, item) => (map.has(key) ? map.get(key).push(item) : map.set(key, [item]));

// Gives the entries of one song one after the other, undefined once there are none left.
function inTurnById(entries) {
  const byId = new Map();
  for (const item of entries) push(byId, item.id, item);
  for (const list of byId.values()) list.reverse();
  return (id) => byId.get(id)?.pop();
}

// as: the id Apple lists the song under, when it is not the one asked for.
const copyOf = ({ key, id, entry, as }) => (as ? { key, id, entry, as } : { key, id, entry });

// The places of the longest run that already stands in the right order: only the others have to move.
function standing(order) {
  const ends = [];  // ends[n]: where the best run of n + 1 items ends
  const before = [];
  order.forEach((value, at) => {
    let low = 0;
    for (let high = ends.length; low < high;) {
      const middle = (low + high) >> 1;
      if (order[ends[middle]] < value) low = middle + 1;
      else high = middle;
    }
    before[at] = low > 0 ? ends[low - 1] : -1;
    ends[low] = at;
  });
  const kept = new Set();
  for (let at = ends.length > 0 ? ends[ends.length - 1] : -1; at >= 0; at = before[at]) kept.add(at);
  return kept;
}

// The moves from one order of entries to another, { entries, before }. Apple moves before an entry only: what has to end
// the playlist goes before the last one, which then goes before it. It also keeps entries moved together in the order they
// stand in, so that one move holds only entries that already follow each other in the right order.
function movesBetween(from, to) {
  const moves = [];
  let current = from;
  const last = to[to.length - 1];
  const wasLast = current[current.length - 1];
  if (last !== wasLast) {
    moves.push({ entries: [last], before: wasLast }, { entries: [wasLast], before: last });
    current = [...current.filter((entry) => entry !== last && entry !== wasLast), wasLast, last];
  }
  const place = new Map(current.map((entry, at) => [entry, at]));
  const stays = standing(to.map((entry) => place.get(entry)));
  let run = [];
  for (let at = to.length - 1; at >= 0; at--) {
    if (stays.has(at)) continue;
    run.unshift(to[at]);
    if (at === 0 || stays.has(at - 1) || place.get(to[at - 1]) > place.get(to[at])) {
      moves.push({ entries: run, before: to[at + run.length] });
      run = [];
    }
  }
  return moves;
}

// The playlist's entries in the source's order, each one the user added staying after the entry it follows.
function inSourceOrder(rest, kept) {
  const head = [];
  const followers = new Map(kept.map((entry) => [entry, []]));
  let group = head;
  for (const entry of rest) {
    if (followers.has(entry)) group = followers.get(entry);
    else group.push(entry);
  }
  return [...head, ...kept.flatMap((entry) => [entry, ...followers.get(entry)])];
}

// What the playlist should hold once `moves` are made. Apple gives an entry it moves a new id.
function movedGoal(order, moves, now) {
  const moved = new Set(moves.flatMap(({ entries }) => entries));
  const songs = new Map(now.map(({ entry, id }) => [entry, id]));
  return order.map((entry) => (moved.has(entry) ? { was: entry, id: songs.get(entry) } : { entry }));
}

// { removes: [entry], moves: [{ entries, before }], adds: [{ ids, before }], goal }: to be done in that order. goal is what
// the playlist should hold then, [{ entry }, { was, id } for one moved, or { key, id } for one added], for settled().
export function planOf({ source, copy, now }) {
  const present = new Set(now.map(({ entry }) => entry));
  const old = new Map(named(copy).map((item) => [item.slot, item]));
  const wanted = named(source).filter(({ id, slot }) => id && (!old.has(slot) || present.has(old.get(slot).entry)));
  const keeps = (item) => old.has(item.slot) && old.get(item.slot).id === item.id;
  const entryOf = (item) => old.get(item.slot).entry;

  const kept = wanted.filter(keeps).map(entryOf);
  const keptSet = new Set(kept);
  const ours = new Set(copy.map(({ entry }) => entry));
  const removes = now.map(({ entry }) => entry).filter((entry) => ours.has(entry) && !keptSet.has(entry));
  const gone = new Set(removes);
  const rest = now.map(({ entry }) => entry).filter((entry) => !gone.has(entry));

  // The user's own order stays as long as the source does not change its own.
  const before = named(copy).map(({ entry }) => entry).filter((entry) => keptSet.has(entry));
  const reordered = before.some((entry, at) => entry !== kept[at]);
  const order = reordered ? inSourceOrder(rest, kept) : rest;
  const moves = reordered && order.length > 1 ? movesBetween(rest, order) : [];

  // A new track goes after the one it follows in the source.
  const after = new Map();
  let previous = "";
  for (const item of wanted) {
    if (keeps(item)) previous = entryOf(item);
    else push(after, previous, { key: item.key, id: item.id });
  }
  const goal = [...(after.get("") || [])];
  for (const item of movedGoal(order, moves, now)) goal.push(item, ...(after.get(item.entry || item.was) || []));

  const adds = [];
  let run = [];
  for (const item of [...goal, { entry: "" }]) {
    if ("key" in item) {
      run.push(item.id);
    } else if (run.length > 0) {
      adds.push({ ids: run, before: item.entry || item.was });
      run = [];
    }
  }
  return { removes, moves, adds, goal };
}

// The copy as the playlist shows it, before planning. An entry of the copy that is gone while the same song sits there unclaimed
// has a new id: Apple gave it one, or the user took it out and put it back. So do songs of the source that are there without
// being in the copy: a stop came before the copy was kept, the copy was lost, or the user had them already.
export function rebound({ source, copy, now }) {
  const present = new Set(now.map(({ entry }) => entry));
  const ours = new Set(copy.map(({ entry }) => entry));
  const nextOf = inTurnById(now.filter(({ entry }) => !ours.has(entry)));
  const claim = (id) => (id && nextOf(id)?.entry) || "";
  const before = named(copy);
  const old = new Map(before.map((item) => [item.slot, item]));
  const wanted = named(source);
  const found = new Map();
  for (const { key, id, slot } of wanted) {
    const item = old.get(slot);
    const same = item?.id === id;
    if (same && present.has(item.entry)) continue;
    const entry = claim(same ? item.as || id : id);
    if (entry) found.set(slot, { key, id, entry, as: same ? item.as : undefined });
  }
  if (copy.length === 0) {
    const places = new Map(now.map(({ entry }, at) => [entry, at]));
    return [...found.values()].sort((a, b) => places.get(a.entry) - places.get(b.entry)).map(copyOf);
  }
  // In the order the source had: what comes new goes after the track it follows, so that it does not look like a new order.
  const after = new Map();
  let previous = "";
  for (const { slot } of wanted) {
    if (old.has(slot)) previous = slot;
    else if (found.has(slot)) push(after, previous, found.get(slot));
  }
  // What the source dropped is still this app's to remove.
  const listed = new Set(wanted.map(({ slot }) => slot));
  return [
    ...(after.get("") || []),
    ...before.flatMap((item) => {
      const kept = found.get(item.slot) || (listed.has(item.slot) || present.has(item.entry) ? item : null);
      return [...(kept ? [kept] : []), ...(after.get(item.slot) || [])];
    }),
  ].map(copyOf);
}

// Whether what the playlist holds shows every change of a plan: Apple writes its library file some seconds after them.
export function shows({ removes, goal }, now, known) {
  const gone = new Set(removes);
  if (now.length !== goal.length || now.some(({ entry }) => gone.has(entry))) return false;
  return goal.every(({ entry, was }, at) => (entry ? entry === now[at].entry : was === now[at].entry || !known.has(now[at].entry)));
}

// The new copy once the changes are made: each track added is paired with the entry Apple gave it. known: the entries there
// before. refused: the keys of what Apple did not take. late: the moves, { entries, before }, that put right what came out of
// order, since Apple adds a hundred songs at a time and the last hundred may be there first. goal: what they should give.
export function settled({ source, copy, goal, now, known }) {
  const held = new Set(now.map(({ entry }) => entry));
  const added = goal.filter(({ entry, was }) => !entry && !held.has(was));
  const fresh = now.filter(({ entry }) => !known.has(entry));
  const taken = new Set();
  const pair = (item, match) => {
    if (!match) return item;
    taken.add(match.entry);
    return { ...item, entry: match.entry, as: match.id === item.id ? undefined : match.id };
  };
  const nextOf = inTurnById(fresh);
  let paired = added.map((item) => pair(item, nextOf(item.id)));
  // Apple may list a song under another id than the one asked for: what is left pairs in order, when nothing is missing.
  const open = paired.filter(({ entry }) => !entry).length;
  const others = fresh.filter(({ entry }) => !taken.has(entry));
  if (open > 0 && open === others.length) {
    let at = 0;
    paired = paired.map((item) => (item.entry ? item : pair(item, others[at++])));
  }

  let landed = 0;
  const placed = goal.map(({ entry, was }) => entry || (held.has(was) ? was : paired[landed++].entry));
  const entries = now.map(({ entry }) => entry);
  const order = inSourceOrder(entries, placed.filter((entry) => held.has(entry)));
  const late = order.length > 1 ? movesBetween(entries, order) : [];

  const waiting = new Map();
  for (const item of paired) if (item.key) push(waiting, item.key, item);
  const renamed = new Map(paired.filter(({ was, entry }) => was && entry).map(({ was, entry }) => [was, entry]));
  const old = new Map(named(copy).map((item) => [item.slot, { ...item, entry: renamed.get(item.entry) || item.entry }]));
  const next = [];
  for (const { key, id, slot } of named(source)) {
    const before = old.get(slot);
    const mine = before && before.id === id ? before : (waiting.get(key) || []).find((item) => item.id === id && item.entry);
    if (!mine) continue;
    if (mine !== before) waiting.set(key, waiting.get(key).filter((item) => item !== mine));
    next.push(copyOf(mine));
  }
  const refused = paired.filter(({ key, entry }) => key && !entry).map(({ key }) => key);
  return { copy: next, refused, late, goal: movedGoal(order, late, now) };
}
