#pragma once
// Where Ampify lays Apple's shade over the playback bar's cover while the pointer is over it (FitShadeToPicture in
// src/win/artwork/artwork_passthrough.cpp): the picture's box, half a pixel past it on each side, in the veil that fills the
// cover's cell.

namespace ampify {

struct ShadeBox {
    double width = 0;
    double height = 0;
    // Its margin in the veil.
    double left = 0;
    double top = 0;
    double right = 0;
    double bottom = 0;
};

// `x` and `y`: the picture's offset in the cell; `veilLeft` and `veilTop`: the veil's own margin there. The half pixel
// past each edge covers the picture's edge: a picture centred in a cell one pixel wider stands half a pixel off, and
// its edge showed as a dark line beside the shade. The far margins take that half pixel back, so that the shade asks
// the veil for no more room than the picture takes: the cell sizes to what it holds, and half a pixel more widened it
// while the veil showed, which put the picture half a pixel further and widened the cell again (51 and then 52 around
// a 50-pixel cover). The song beside the cover moved right under the pointer.
inline ShadeBox ShadeOverPicture(double x, double y, double width, double height, double veilLeft, double veilTop) {
    constexpr double kOverlap = 0.5;
    ShadeBox box;
    box.width = width + 2 * kOverlap;
    box.height = height + 2 * kOverlap;
    box.left = x - veilLeft - kOverlap;
    box.top = y - veilTop - kOverlap;
    box.right = -kOverlap;
    box.bottom = -kOverlap;
    return box;
}

}  // namespace ampify
