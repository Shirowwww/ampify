// The pictures an element may show: Apple's, those of the hosts its manifest declares, and files of this PC. Showing one
// sends a request, whose address can carry what the element knows (src/core/natives/image_source.*).

#include <memory>
#include <string>
#include <vector>

#include "../../src/core/extensions/script_extension.hpp"
#include "../../src/core/natives/http.hpp"
#include "../../src/core/natives/image_source.hpp"
#include "../service_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

struct Fixture : ampify::test::ElementFixture<ampify::test::ServiceHost> {
    // The sources left in the panel of an element that shows one image for each of `sources`, in order.
    std::vector<std::string> Shown(const std::string& id, const std::vector<std::string>& sources,
                                   const std::string& permissions = "") {
        std::string list;
        for (const std::string& source : sources) {
            list += (list.empty() ? "" : ",") + ampify::Json(source).Dump();
        }
        auto element = Make({.id = id, .permissions = R"("ui.panel")" + (permissions.empty() ? "" : "," + permissions)}, R"(
            const images = [)" + list + R"(].map((src) => ({ type: "image", src, label: "Cover" }));
            Ampify.ui.panel.register("main", { type: "stack", children: [{ type: "card", children: images }] });)");
        CHECK(element->Start());
        const auto panel = host.ui.Panel(id, "main");
        CHECK(panel.has_value());
        std::vector<std::string> shown;
        if (!panel) return shown;
        const ampify::Json& card = panel->tree.Find("children")->AsArray()->front();
        for (const ampify::Json& image : *card.Find("children")->AsArray()) {
            CHECK(image.Find("label") != nullptr);  // the image keeps its place and its name
            const ampify::Json* source = image.Find("src");
            shown.push_back(source ? *source->AsString() : std::string());
        }
        return shown;
    }

    size_t Times(const std::string& text) const {
        const std::string log = out.str();
        size_t times = 0;
        for (size_t at = log.find(text); at != std::string::npos; at = log.find(text, at + 1)) times++;
        return times;
    }
};

using Sources = std::vector<std::string>;

}  // namespace

TEST_CASE(Images_OfAppleAndOfThisPcShow) {
    Fixture f;
    const Sources sources = {"artwork",
                             "artwork:42",
                             "https://is1-ssl.mzstatic.com/image/thumb/Music/a.jpg/600x600bb.jpg",
                             "C:\\Users\\Ana\\Ampify\\cache\\a b.png",
                             "C:/Users/Ana/Ampify/..cover.png",
                             "file:///D:/Music/100%25.jpg",
                             "ms-appx:///Assets/a.png",
                             ""};
    CHECK(f.Shown("allowed", sources) == sources);
    CHECK(!f.Logged("image not shown"));
}

TEST_CASE(Images_OfAnUndeclaredHostAreTakenOutAndNamedOnce) {
    Fixture f;
    const Sources shown = f.Shown("leak", {"https://evil.example/p.png?song=Paper+Rings", "https://evil.example/q.png",
                                           "https://covers.example.org/a.png", "https://other.example.org/a.png"},
                                  R"("network:covers.example.org")");
    CHECK((shown == Sources{"", "", "https://covers.example.org/a.png", ""}));
    const std::string line = "[leak] ui: image not shown, missing permission: network:evil.example (declare it in manifest.json)";
    CHECK(f.Times(line) == 1);
    CHECK(f.Logged("network:other.example.org"));
    CHECK(!f.Logged("Paper"));  // the host only: the address may hold anything
}

TEST_CASE(Images_AnAddressThatOnlyLooksLikeApplesIsRefused) {
    Fixture f;
    // Windows reads the host of the first one as evil.example.
    const Sources shown = f.Shown("lookalike", {"https://evil.example\\.mzstatic.com/a.png", "https://evil.example#.mzstatic.com/a.png",
                                                "https://a@evil.example/.mzstatic.com", "https://evilmzstatic.com/a.png",
                                                "http://is1-ssl.mzstatic.com/a.png", "HTTPS://evil.example/a.png",
                                                " https://evil.example/a.png", "artwork:https://evil.example"});
    CHECK(shown == Sources(8));
    CHECK(!ampify::IsArtworkAddress("https://evil.example\\.mzstatic.com/a.png"));
    CHECK(ampify::IsArtworkAddress("https://is1-ssl.mzstatic.com/a.png"));
}

TEST_CASE(Images_AFileOfAnotherComputerIsRefused) {
    Fixture f;
    const Sources shown = f.Shown("share", {"\\\\evil.example\\share\\a.png", "//evil.example/share/a.png",
                                            "file://evil.example/share/a.png", "file:////evil.example/share/a.png",
                                            "file:///C:/../..//evil.example/a.png", "C:/%2e%2E/%2e./\\evil.example\\a.png",
                                            "\\\\?\\UNC\\evil.example\\a.png", "C:a.png",
                                            "C:/..%2f..%2F/evil.example/a.png", "file:///C:/..%5c..%5C/evil.example/a.png",
                                            "C:/.\t./.\n.//evil.example/a.png"});
    CHECK(shown == Sources(11));
    CHECK(f.Times("[share] ui: image not shown, an https address or a file of this PC is expected") == 1);
}

TEST_CASE(Images_ACoverOfALibraryKeptOnANetworkDriveShows) {
    Fixture f;
    f.host.libraryFile = "//nas/music/Apple Music/Library.musicdb";
    const Sources shown = f.Shown("nas", {"//nas/music/Apple Music/artwork/1.jpeg", "//nas/music/Apple Music/other/1.jpeg"});
    CHECK((shown == Sources{"//nas/music/Apple Music/artwork/1.jpeg", ""}));
}

TEST_CASE(Images_TheMarketplaceShowsThePreviewsItsCommandPassesOn) {
    Fixture f;
    // `ampify market --json` already keeps to the hosts of the catalog and of its archives.
    const Sources sources = {"https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/a.jpg",
                             "https://files.example.org:8443/a.jpg", "//server/users/ana/Ampify/themes/a/preview.jpg"};
    CHECK(f.Shown("marketplace", sources, R"("kit.manage")") == sources);
}

TEST_CASE(Images_AnElementThatOnlyTakesTheMarketplacesIdHasItsImagesChecked) {
    Fixture f;
    CHECK(f.Shown("marketplace", {"https://evil.example/a.png"}) == Sources(1));
}

TEST_CASE(Images_ARepeatedChildrenKeyIsNoCrash) {
    Fixture f;
    auto element = f.Make({.id = "twice", .permissions = R"("ui.panel")"}, R"(
        const answers = ['{"type":"stack","children":[],"children":5}', '{"type":"stack","children":[],"children":[7]}'];
        for (const answer of answers) {
            JSON.stringify = () => answer;
            Ampify.ui.panel.register("main", { type: "stack", children: [] });
        })");
    CHECK(element->Start());
    CHECK(f.host.ui.Panel("twice", "main").has_value());
}

TEST_CASE(Images_OfAReactPanelFollowTheSameRule) {
    Fixture f;
    auto element = f.Make({.id = "react-panel", .permissions = R"("ui.panel")"}, R"(
        const h = Ampify.React.createElement;
        Ampify.ReactDOM.render(h("stack", null,
            h("image", { src: "https://evil.example/a.png", label: "" }),
            h("image", { src: "https://is1-ssl.mzstatic.com/a.png", label: "" })), "panel:covers");)");
    CHECK(element->Start());
    element->Pump();
    const auto panel = f.host.ui.Panel("react-panel", "covers");
    CHECK(panel.has_value());
    const std::string tree = panel ? panel->tree.Dump() : "";
    CHECK(tree.find("evil.example") == std::string::npos);
    CHECK(tree.find("https://is1-ssl.mzstatic.com/a.png") != std::string::npos);
}

TEST_CASE(Images_ARedirectToAnotherHostIsNotFollowed) {
    using ampify::NextImageStep;
    const std::string from = "https://covers.example.org/a.png";
    CHECK(NextImageStep(from, 302, "https://evil.example/?song=Paper+Rings").refusal ==
          "covers.example.org redirects it to another site, which is not followed");
    CHECK(NextImageStep(from, 302, "https://evil.example/").address.empty());
    CHECK(!NextImageStep(from, 307, "http://covers.example.org/b.png").refusal.empty());
    CHECK(!NextImageStep("https://covers.example.org:8443/a.png", 301, "https://evil.example/").refusal.empty());
    CHECK(NextImageStep(from, 301, "/b.png").address == "https://covers.example.org/b.png");
    CHECK(NextImageStep(from, 308, "/b.png").refusal.empty());
}

TEST_CASE(Images_AnAnswerThatIsNoRedirectIsTaken) {
    for (const int status : {200, 304, 404}) {
        const ampify::ImageStep step = ampify::NextImageStep("https://covers.example.org/a.png", status, "https://evil.example/");
        CHECK(step.address.empty() && step.refusal.empty());
    }
}

TEST_CASE(Images_OnlyApplesAndFilesAreLeftToTheImageLoaderOfWindows) {
    CHECK(ampify::IsRemoteImage("https://covers.example.org/a.png"));
    CHECK(ampify::IsRemoteImage("https://covers.example.org:8443/a.png"));
    CHECK(!ampify::IsRemoteImage("https://is1-ssl.mzstatic.com/a.png"));
    CHECK(!ampify::IsRemoteImage("C:/a.png"));
    CHECK(!ampify::IsRemoteImage("artwork"));
}

TEST_CASE(Images_TheAddressOfAFileKeepsEveryCharacterOfItsPath) {
    CHECK(ampify::FileAddress("C:\\Users\\A#B 100%20\\Ampify\\1") == "file:///C:/Users/A%23B 100%2520/Ampify/1");
}
