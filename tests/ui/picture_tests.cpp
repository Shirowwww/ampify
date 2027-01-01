// Ampify.picture: what a description may ask for, and the files kept for it.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "../../src/core/base/text_util.hpp"
#include "../../src/core/kit/output_files.hpp"
#include "../../src/core/ui/picture.hpp"
#include "../pump.hpp"
#include "../service_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

using ampify::Json;
using ampify::Picture;
using ampify::PictureItem;

std::string Refusal(const std::string& json) {
    std::string error;
    const std::optional<Json> description = Json::Parse(json);
    if (!description) return "not JSON";
    return ampify::ReadPicture(*description, &error) ? "" : error;
}

std::string With(const std::string& items) {
    return R"({"width":1080,"height":1920,"background":"#5a2338","items":[)" + items + "]}";
}

struct PainterHost : ampify::test::ServiceHost, ampify::PictureHost {
    std::filesystem::path pictures;
    std::vector<std::string> images;
    std::string copied;
    std::string saved;

    std::optional<std::string> DrawPicture(const Picture&, const std::vector<std::string>& files, std::string*) override {
        std::lock_guard<std::mutex> lock(httpMutex);  // called from a worker thread
        images = files;
        return "png bytes";
    }
    std::filesystem::path PicturesFolder(const std::string&) override { return pictures; }
    bool CopyPicture(const std::string& png) override {
        copied = png;
        return true;
    }
    bool SavePicture(const std::string& id, const std::string& name, const std::string& png, std::string*) override {
        saved = id + "/" + name + "=" + png;
        return true;
    }
    void* QueryCapability(std::string_view name) override {
        if (void* found = Offer<ampify::PictureHost>(name, this)) return found;
        return ServiceHost::QueryCapability(name);
    }
};

}  // namespace

TEST_CASE(Picture_ReadsBoxesImagesAndTexts) {
    const std::optional<Json> description = Json::Parse(With(
        R"j({"box":"linear-gradient(#000000, #ffffff)","width":10,"height":20,"cornerRadius":4},)j"
        R"({"image":"https://is1.mzstatic.com/a.jpg","x":5,"y":6,"width":720,"height":720},)"
        R"({"text":"412 h","x":70,"y":900,"width":900,"size":180,"weight":700,"color":"#80FFFFFF","align":"right"})"));
    std::string error;
    const std::optional<Picture> picture = ampify::ReadPicture(*description, &error);
    CHECK(picture.has_value());
    if (!picture) return;
    CHECK(picture->width == 1080 && picture->height == 1920);
    CHECK(picture->items.size() == 3);
    CHECK(picture->items[0].kind == PictureItem::Kind::Box && picture->items[0].fill.gradient);
    CHECK(picture->items[1].kind == PictureItem::Kind::Image && picture->items[1].y == 6);
    CHECK(picture->items[2].kind == PictureItem::Kind::Text && picture->items[2].color.a == 0x80);
    CHECK(picture->items[2].align == "right" && picture->items[2].maxLines == 1);
}

TEST_CASE(Picture_SaysWhatIsWrong) {
    CHECK(Refusal(R"({"width":5000,"height":100,"background":"#000000","items":[]})") ==
          "width expects a number between 16 and 2160");
    CHECK(Refusal(R"({"width":100,"height":100,"background":"accent","items":[]})") ==
          "background expects #RRGGBB, #AARRGGBB or linear-gradient(#top, #bottom)");
    CHECK(Refusal(R"({"width":100,"height":100,"background":"#000000"})") == "items must be a list");
    CHECK(Refusal(With(R"({"width":10,"height":10})")) == "items[0]: an item has a box, an image or a text");
    CHECK(Refusal(With(R"({"text":"a","width":10},{"text":"b","width":10,"size":1})")) ==
          "items[1]: size expects a number between 8 and 400");
    CHECK(Refusal(With(R"({"box":"#000000","width":10})")) == "items[0]: height expects a number between 1 and 4320");
    std::string many;
    for (std::size_t i = 0; i <= ampify::kMaxPictureItems; i++) many += (i ? "," : "") + std::string(R"({"text":"a","width":10})");
    CHECK(Refusal(With(many)) == "64 items at most");
}

TEST_CASE(Picture_KeepsTheLastOnesOnly) {
    ampify::test::ScratchDir folder("pictures");
    ampify::WriteFileAtomically(folder.path() / "notes.txt", "mine");
    std::string last;
    for (int i = 0; i < 20; i++) last = ampify::KeepPicture(folder.path(), "picture " + std::to_string(i));
    CHECK(ampify::IsKeptPictureName(last));
    CHECK(ampify::ReadWholeFile(folder.path() / last).value_or("") == "picture 19");
    int kept = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder.path())) {
        if (ampify::IsKeptPictureName(ampify::PathToUtf8(entry.path().filename()))) kept++;
    }
    CHECK(kept == 12);
    CHECK(std::filesystem::exists(folder.path() / "notes.txt"));
    CHECK(!ampify::IsKeptPictureName("../secret.png"));
    CHECK(!ampify::IsKeptPictureName("0123456789abcdef0123456789abcdeF.png"));
}

TEST_CASE(Picture_TheOneJustDrawnStaysWhateverTheClockSays) {
    ampify::test::ScratchDir folder("pictures");
    for (int i = 0; i < 12; i++) {
        const std::string name = ampify::KeepPicture(folder.path(), "picture " + std::to_string(i));
        std::filesystem::last_write_time(folder.path() / name,
                                         std::filesystem::file_time_type::clock::now() + std::chrono::hours(2));
    }
    const std::string drawn = ampify::KeepPicture(folder.path(), "after the clock went back");
    CHECK(ampify::ReadWholeFile(folder.path() / drawn).value_or("") == "after the clock went back");
}

TEST_CASE(Picture_IsDrawnThenCopiedAndSaved) {
    ampify::test::ServiceFixture<PainterHost> f;
    ampify::test::ScratchDir folder("pictures");
    f.host.pictures = folder.path();
    f.host.httpResponse = {200, "jpeg bytes"};
    auto element = f.Make("share", R"(
        Ampify.picture.draw({ width: 100, height: 100, background: "#000000",
                              items: [{ text: "a", width: 10 }, { image: "https://is1.mzstatic.com/a.jpg", width: 10, height: 10 }] })
          .then((picture) => Ampify.log("drawn " + picture.src.endsWith(".png") + " " + picture.copy() + " " + picture.save("a.png")));)",
        R"("clipboard.write", "fs.output")");
    CHECK(element->Start());
    CHECK(ampify::test::PumpUntil(*element, [&] { return f.Logged("[share] drawn true true true"); }));
    CHECK(f.host.images.size() == 2 && f.host.images[0].empty() && f.host.images[1] == "jpeg bytes");
    CHECK(f.host.copied == "png bytes");
    CHECK(f.host.saved == "share/a.png=png bytes");
    element->Stop();
}

TEST_CASE(Picture_TakesApplesArtworksAlone) {
    ampify::test::ServiceFixture<PainterHost> f;
    auto element = f.Make("share", R"(
        const draw = (image) => Ampify.picture.draw({ width: 100, height: 100, background: "#000000", items: [{ image, width: 10, height: 10 }] });
        for (const image of ["https://example.com/a.jpg", "C:/Users/me/a.jpg"]) draw(image).then(() => Ampify.log("drawn"), (e) => Ampify.log("refused " + e.message));)");
    CHECK(element->Start());
    CHECK(ampify::test::PumpUntil(*element, [&] { return f.Logged("[share] refused picture.draw: an image is an artwork of Apple Music"); }));
    CHECK(f.host.RequestCount() == 0);
    CHECK(!f.Logged("[share] drawn"));
    element->Stop();
}

TEST_CASE(Picture_TakesTheCoversOfTheLibraryAndNoOtherFile) {
    ampify::test::ServiceFixture<PainterHost> f;
    ampify::test::ScratchDir folder("library-covers");
    std::filesystem::create_directories(folder.path() / "artwork");
    std::ofstream(folder.path() / "artwork" / "a_sk1.png") << "own cover";
    std::ofstream(folder.path() / "other.png") << "not a cover";
    f.host.pictures = folder.path() / "pictures";
    f.host.libraryFile = folder.path() / "Library.musicdb";
    const std::string root = folder.path().generic_string();
    auto element = f.Make("share", R"(
        const draw = (image) => Ampify.picture.draw({ width: 100, height: 100, background: "#000000", items: [{ image, width: 10, height: 10 }] });
        draw(")" + root + R"(/artwork/a_sk1.png").then(() => Ampify.log("drawn"), (e) => Ampify.log("failed " + e.message));
        for (const image of [")" + root + R"(/other.png", ")" + root + R"(/artwork/../other.png"]) draw(image).then(() => Ampify.log("wrong"), () => Ampify.log("refused"));)");
    CHECK(element->Start());
    CHECK(ampify::test::PumpUntil(*element, [&] { return f.Logged("[share] drawn") && f.Logged("[share] refused"); }));
    CHECK(!f.Logged("[share] wrong") && f.host.RequestCount() == 0);
    CHECK(f.host.images.size() == 1 && f.host.images[0] == "own cover");
    element->Stop();
}

TEST_CASE(Picture_IsSavedAsAPngInTheOutputFolder) {
    ampify::test::ScratchDir root("output");
    std::string error;
    CHECK(ampify::WriteOutputPicture(root.path(), "share", "year.png", "bytes", &error));
    CHECK(ampify::ReadWholeFile(root.path() / "share" / "year.png").value_or("") == "bytes");
    CHECK(!ampify::WriteOutputPicture(root.path(), "share", "year.txt", "bytes", &error));
    CHECK(!ampify::WriteOutputPicture(root.path(), "share", "../year.png", "bytes", &error));
    CHECK(!ampify::IsValidOutputName("year.png"));
}

TEST_CASE(Picture_OfTheElementShowsFromAProfileOnANetworkShare) {
    ampify::test::ElementFixture<PainterHost> f;
    f.host.pictures = "//server/users/ana/Ampify/cache/share/pictures";
    auto element = f.Make({.id = "share", .permissions = R"("ui.panel")"}, R"(
        const image = (src) => ({ type: "image", src });
        Ampify.ui.panel.register("main", { type: "stack", children: [
            image("//server/users/ana/Ampify/cache/share/pictures/a.png"), image("//server/users/bob/a.png")] });)");
    CHECK(element->Start());
    const auto panel = f.host.ui.Panel("share", "main");
    const std::string tree = panel ? panel->tree.Dump() : "";
    CHECK(tree.find("pictures/a.png") != std::string::npos);
    CHECK(tree.find("bob") == std::string::npos);
}
