// Where the app's pages are, and what each one shows.
import * as lists from "../lib/lists.js";

export const HOME = "/playlist-import";
export const JOB = HOME + "/import";
export const LIST = HOME + "/playlist";

export const shown = { job: null, uid: "" };

export function showJob(job) {
  shown.job = job;
  lists.changed();
  Ampify.ui.navigate(JOB);
}

export function showList(uid) {
  shown.uid = uid;
  lists.changed();
  Ampify.ui.navigate(LIST);
}

// Of a list forgotten since, there is nothing to open.
export function openPlaylist(uid) {
  const list = lists.get(uid);
  if (list) Ampify.playlists.open(list.playlist);
  else Ampify.ui.navigate(HOME);
}
