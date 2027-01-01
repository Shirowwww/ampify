// Module fs: Ampify.fs.writeText, a text file in the element's output folder (<kit>\output\<id>\), for programs such as
// OBS, and Ampify.fs.openText, the text of a file the user picks. Nothing else on disk can be reached.
// Natives: src/core/natives/fs.cpp.

namespace ampify::prelude {

extern const char kFs[];
const char kFs[] = R"AMPIFYJS(
  Ampify.fs = {
    writeText(name, content) {
      return native.fsWrite(text(name), content === undefined || content === null ? "" : text(content));
    },
    // Shows Windows' "Open" window. options.types: extensions without a dot, ["csv", "json"]. Resolves with
    // { name, text }, or null when the user picks nothing. 16 MB at most. Permission fs.open.
    openText(options = {}) {
      const types = [].concat((options && options.types) || []).map((type) => text(type));
      return dispatch.request(() => native.fsOpen(JSON.stringify(types))).then((answer) => {
        if (answer.status !== 200) throw new Error("fs.openText: " + answer.text);
        return JSON.parse(answer.text);
      });
    },
  };
)AMPIFYJS";

}  // namespace ampify::prelude
