// Module library: Ampify.library.tracks, the tracks of the user's Apple Music library with their play counts, read
// from Apple Music's library file, and Ampify.library.artwork, their covers. Natives: src/core/natives/library.cpp.

namespace ampify::prelude {

extern const char kLibrary[];
const char kLibrary[] = R"AMPIFYJS(
  // The tracks come in parts, each in a turn of its own: a large library parsed at once would outlast the time an
  // element may take, and hold the other elements up.
  const readTracks = async () => {
    const answer = await dispatch.request(() => native.libraryTracks());
    if (answer.status !== 200) throw new Error("library.tracks: " + answer.text);
    const { reading, parts } = JSON.parse(answer.text);
    const tracks = [];
    for (let index = 0; index < parts; index++) {
      const part = native.libraryPart(reading, index);
      if (part === undefined) return readTracks();  // Apple Music has written its library since
      for (const track of JSON.parse(part)) tracks.push(track);
      await new Promise((resolve) => setTimeout(resolve, 0));
    }
    return tracks;
  };

  Ampify.library = {
    tracks: () => readTracks(),
    // An image node's src for a song of the library, one's own files included, or "".
    artwork(persistentId) {
      return dispatch.request(() => native.libraryArtwork(String(persistentId))).then((answer) => answer.text);
    },
  };
)AMPIFYJS";

}  // namespace ampify::prelude
