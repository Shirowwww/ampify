#pragma once

// Apple draws each word of its word-by-word lyrics into a picture of whole pixels, then lays it stretched by a fraction
// of a pixel and between two pixels (58.161 across, 8.7 down): every letter is resampled, softer than the text around
// it. What Ampify needs to lay the words on the pixels, in the composition's units: one is `scale` pixels wide.
// Portable; the Windows side is src/win/lyrics/lyrics_sharp.cpp.

namespace ampify {

// `value` moved to the nearest pixel.
float OnPixel(float value, float scale);

// A rise of whole pixels, never more than `height` unless that is under one: a word ends its rise on a pixel.
float RiseOnPixels(float height, float scale);

// Whether a picture `pixels` wide or high was drawn for a visual of `size`, its size only rounded: shown as it is, it
// fills the visual. False once the window went to a screen of another scale, until Apple draws the word again.
bool DrawnToSize(float pixels, float size, float scale);

}  // namespace ampify
