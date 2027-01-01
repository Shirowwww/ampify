// Module playlists: Ampify.playlists, the playlists of the user's library, read from Apple Music's library file, and
// those an element makes and keeps up to date. Natives: src/core/natives/playlists.cpp.

namespace ampify::prelude {

extern const char kPlaylists[];
const char kPlaylists[] = R"AMPIFYJS(
  const playlistRequest = (name, start) => dispatch.request(start).then((answer) => {
    if (answer.status === 200) return JSON.parse(answer.text);
    const error = new Error("playlists." + name + ": " + answer.text);
    if (answer.status === 422) error.name = "CoverRefused";
    throw error;
  });
  const listOf = (values) => JSON.stringify((Array.isArray(values) ? values : [values]).map((value) => text(value)));
  const detailsOf = (details) => {
    const { name, description } = details || {};
    return JSON.stringify({
      name: name === undefined ? undefined : text(name),
      description: description === undefined ? undefined : text(description),
    });
  };

  // Apple Music writes its library file about 15 seconds after a change: what list and tracks read is that old at most.
  Ampify.playlists = Object.freeze({
    // [{ id, name, count, mine }]; mine: this element made it, and may change it.
    list: () => playlistRequest("list", () => native.playlistsList()),
    // [{ entry, persistentId, catalogId, title, artist, album, durationMs }] in order, or null without such a playlist.
    // entry names the place in the playlist, for add, move and remove.
    tracks: (id) => playlistRequest("tracks", () => native.playlistTracks(text(id))),
    // details: { name, description, cover }, cover the https address of a picture. Resolves with the new playlist's id.
    // An error named CoverRefused: the picture is what failed, and nothing was made.
    create: (details) => playlistRequest("create", () => native.playlistCreate(detailsOf(details), text((details || {}).cover ?? "")))
      .then((made) => made.id),
    edit: (id, details) => playlistRequest("edit", () => native.playlistEdit(text(id), detailsOf(details))).then(() => {}),
    // songs: catalog ids, in order, repeats included. options.before: an entry; without it they go to the end.
    add: (id, songs, options = {}) => playlistRequest("add", () =>
      native.playlistAdd(text(id), listOf(songs), text((options || {}).before ?? ""))).then(() => {}),
    move: (id, entries, options = {}) => playlistRequest("move", () =>
      native.playlistMove(text(id), listOf(entries), text((options || {}).before ?? ""))).then(() => {}),
    // Its page in Apple Music, as a click on it in the sidebar.
    open: (id) => native.playlistOpen(text(id)),
    remove: (id, entries) => playlistRequest("remove", () => native.playlistRemove(text(id), listOf(entries))).then(() => {}),
  });
)AMPIFYJS";

}  // namespace ampify::prelude
