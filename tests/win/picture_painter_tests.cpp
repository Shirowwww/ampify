// The pictures of Ampify.picture as Windows draws them: read back pixel by pixel.

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "../../src/core/base/json.hpp"
#include "../../src/core/ui/picture.hpp"
#include "../../src/win/artwork/picture_painter.hpp"
#include "../../src/win/artwork/wic_image.hpp"
#include "../test.hpp"

namespace {

struct Pixel {
    int r, g, b;
    bool Near(int red, int green, int blue) const {
        const auto close = [](int a, int b) { return a - b < 4 && b - a < 4; };
        return close(r, red) && close(g, green) && close(b, blue);
    }
};

std::string Png(const std::string& json, const std::vector<std::string>& images) {
    std::string error;
    const std::optional<ampify::Json> description = ampify::Json::Parse(json);
    const std::optional<ampify::Picture> picture = description ? ampify::ReadPicture(*description, &error) : std::nullopt;
    if (!picture) return {};
    return ampify::win::PaintPicture(*picture, images, &error).value_or("");
}

struct Drawn {
    std::optional<ampify::RgbaImage> image;
    explicit Drawn(const std::string& json, const std::vector<std::string>& images = {})
        : image(ampify::win::DecodeWithWic(Png(json, images), std::numeric_limits<std::uint32_t>::max())) {}

    Pixel At(std::uint32_t x, std::uint32_t y) const {
        const std::uint8_t* at = image->pixels.data() + (static_cast<std::size_t>(y) * image->width + x) * 4;
        return {at[0], at[1], at[2]};
    }
    // How many pixels of the columns [from, to) are not the black of the background.
    int Lit(std::uint32_t from, std::uint32_t to) const {
        int lit = 0;
        for (std::uint32_t y = 0; y < image->height; y++) {
            for (std::uint32_t x = from; x < to; x++) lit += At(x, y).Near(0, 0, 0) ? 0 : 1;
        }
        return lit;
    }
};

}  // namespace

TEST_CASE(PicturePainter_DrawsItemsInOrderOnTheBackground) {
    const Drawn drawn(R"({"width":100,"height":50,"background":"#102030","items":[)"
                      R"({"box":"#FF0000","x":10,"y":10,"width":40,"height":30},)"
                      R"({"box":"#0000FF","x":30,"y":10,"width":40,"height":30,"cornerRadius":15}]})");
    CHECK(drawn.image && drawn.image->width == 100 && drawn.image->height == 50);
    if (!drawn.image) return;
    CHECK(drawn.At(5, 5).Near(0x10, 0x20, 0x30));
    CHECK(drawn.At(15, 25).Near(255, 0, 0));
    CHECK(drawn.At(50, 25).Near(0, 0, 255));
    CHECK(drawn.At(31, 11).Near(255, 0, 0));  // the rounded corner lets the box under it show
}

TEST_CASE(PicturePainter_DrawsAGradientFromTheTop) {
    const Drawn drawn(R"j({"width":20,"height":200,"background":"linear-gradient(#000000, #FFFFFF)","items":[]})j");
    CHECK(drawn.image.has_value());
    if (!drawn.image) return;
    CHECK(drawn.At(10, 1).r < 10 && drawn.At(10, 198).r > 245);
    CHECK(drawn.At(10, 50).r < drawn.At(10, 150).r);
}

TEST_CASE(PicturePainter_FillsAnAreaWithTheMiddleOfAnImage) {
    // A 40 x 20 image: red, then green over the middle half, then blue.
    const std::string wide = Png(R"({"width":40,"height":20,"background":"#FF0000","items":[)"
                                 R"({"box":"#00FF00","x":10,"width":20,"height":20},{"box":"#0000FF","x":30,"width":10,"height":20}]})", {});
    CHECK(!wide.empty());
    for (const char* corner : {"0", "6"}) {
        const Drawn drawn(std::string(R"({"width":60,"height":60,"background":"#000000","items":[)") +
                              R"({"image":"https://a.mzstatic.com/a","x":10,"y":10,"width":40,"height":40,"cornerRadius":)" + corner + "}]}",
                          {wide});
        CHECK(drawn.image.has_value());
        if (!drawn.image) return;
        CHECK(drawn.At(14, 30).Near(0, 255, 0) && drawn.At(30, 30).Near(0, 255, 0) && drawn.At(45, 30).Near(0, 255, 0));
        CHECK(drawn.At(5, 30).Near(0, 0, 0) && drawn.At(55, 30).Near(0, 0, 0));
    }
}

TEST_CASE(PicturePainter_LeavesOutAnImageItCannotRead) {
    const Drawn drawn(R"({"width":40,"height":40,"background":"#000000","items":[)"
                      R"({"image":"https://a.mzstatic.com/a","width":40,"height":40},{"box":"#FFFFFF","x":20,"width":20,"height":40}]})",
                      {"not an image", ""});
    CHECK(drawn.image.has_value());
    if (!drawn.image) return;
    CHECK(drawn.At(5, 5).Near(0, 0, 0) && drawn.At(30, 5).Near(255, 255, 255));
}

TEST_CASE(PicturePainter_KeepsATextInItsWidth) {
    const Drawn drawn(R"({"width":300,"height":60,"background":"#000000","items":[)"
                      R"({"text":"A very long title that goes on and on","x":20,"y":5,"width":120,"size":24,"weight":700}]})");
    CHECK(drawn.image.has_value());
    if (!drawn.image) return;
    CHECK(drawn.Lit(20, 140) > 300);
    CHECK(drawn.Lit(142, 300) == 0);
}

TEST_CASE(PicturePainter_SetsATextToTheRight) {
    const Drawn drawn(R"({"width":200,"height":40,"background":"#000000","items":[)"
                      R"({"text":"12","y":5,"width":200,"size":24,"align":"right"}]})");
    CHECK(drawn.image.has_value());
    if (!drawn.image) return;
    CHECK(drawn.Lit(0, 150) == 0 && drawn.Lit(150, 200) > 50);
}

TEST_CASE(PicturePainter_DrawsAnEmojiInItsColours) {
    const Drawn drawn(R"({"width":60,"height":60,"background":"#000000","items":[)"
                      R"({"text":"\u2764\uFE0F","y":5,"width":60,"size":32}]})");
    CHECK(drawn.image.has_value());
    if (!drawn.image) return;
    int red = 0;
    for (std::uint32_t y = 0; y < drawn.image->height; y++) {
        for (std::uint32_t x = 0; x < drawn.image->width; x++) {
            const Pixel at = drawn.At(x, y);
            red += at.r > at.g + 80 ? 1 : 0;
        }
    }
    CHECK(red > 50);  // the text is white
}
