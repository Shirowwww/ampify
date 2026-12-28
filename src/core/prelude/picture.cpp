// Module picture: Ampify.picture, an image drawn from a description (boxes, artworks, texts), to show, copy or save.
// Natives: src/core/natives/picture.cpp; the description is src/core/ui/picture.hpp.

namespace ampify::prelude {

extern const char kPicture[];
const char kPicture[] = R"AMPIFYJS(
  Ampify.picture = Object.freeze({
    // { width, height, background, items: [{ box | image | text, x, y, width, height... }] }, in pixels. Resolves with
    // { src, copy(), save(name) }: src goes in an image node, copy takes clipboard.write, save takes fs.output and opens
    // the folder on the file. Rejects with the reason when it cannot be drawn.
    draw(description) {
      return dispatch.request(() => native.pictureDraw(JSON.stringify(description))).then((answer) => {
        if (answer.status !== 200) throw new Error("picture.draw: " + answer.text);
        const { src, name } = JSON.parse(answer.text);
        return Object.freeze({
          src,
          copy: () => native.pictureCopy(name),
          save: (file) => native.pictureSave(name, text(file)),
        });
      });
    },
  });
)AMPIFYJS";

}  // namespace ampify::prelude
