// Module artwork: Ampify.artwork, the move of a theme's artwork layers (`.window::before { content: artwork; }`).
// Natives: src/core/natives/artwork.cpp. For themes, no permission.

namespace ampify::prelude {

extern const char kArtwork[];
const char kArtwork[] = R"AMPIFYJS(
  Ampify.artwork = Object.freeze({
    // keyframes: [{ at, scale, x, y, rotate, easing }], at in ms from now. Takes over from the pose on screen, and the
    // layers go back to rest after the last one. True when the theme has a layer to move.
    play: (keyframes) => native.artworkPlay(JSON.stringify(keyframes) || ""),
    rest: () => native.artworkRest(),
  });
)AMPIFYJS";

}  // namespace ampify::prelude
