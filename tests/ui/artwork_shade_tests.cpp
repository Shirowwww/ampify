#include "../../src/core/ui/artwork_shade.hpp"
#include "../test.hpp"

using ampify::ShadeBox;
using ampify::ShadeOverPicture;

// The shade stands half a pixel past the cover on each side, and asks the veil for the cover's room only: the cell
// sized to it, and half a pixel more widened the cell under the pointer (51, then 52, around a 50-pixel cover).
TEST_CASE(ArtworkShade_CoversTheCoversEdgesAndAsksForNoMoreRoomThanTheCover) {
    const ShadeBox box = ShadeOverPicture(0, 0, 50, 50, 0, 0);
    CHECK(box.width == 51 && box.height == 51);
    CHECK(box.left == -0.5 && box.top == -0.5);
    CHECK(box.left + box.width + box.right == 50);   // the room it asks for across: the cover's
    CHECK(box.top + box.height + box.bottom == 50);  // and down
}

// In a cell larger than the cover (Artwork: 55 by 66 around a 54-pixel cover), the shade follows the cover's place in
// it, less the veil's own margin, and still asks for no more than the cover's far edges.
TEST_CASE(ArtworkShade_FollowsTheCoverInALargerCell) {
    const ShadeBox box = ShadeOverPicture(0.5, 6, 54, 54, 0, 2);
    CHECK(box.left == 0 && box.top == 3.5);
    CHECK(box.left + box.width + box.right == 54.5);
    CHECK(box.top + box.height + box.bottom == 58);  // the cover's foot in the veil, which starts 2 down
}
