// The pictures an element may show: Apple's, those of the hosts its manifest declares, and files of this PC. Showing one
// sends a request, whose address can carry what the element knows (src/core/natives/image_source.*).

#include <memory>
#include <string>
#include <vector>

#include "../../src/core/extensions/script_extension.hpp"
#include "../../src/core/natives/http.hpp"
#include "../service_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

struct Fixture : ampify::test::ElementFixture<ampify::test::ServiceHost> {
    // The sources left in the panel of an element that shows one image for each of `sources`, in order.
    std::vector<std::string> Shown(const std::string& id, const std::vector<std::string>& sources,
                                   const std::string& network = "") {
        std::string list;
        for (const std::string& source : sources) {
            list += (list.empty() ? "" : ",") + ampify::Json(source).Dump();
        }
        auto element = Make({.id = id, .permissions = R"("ui.panel")" + (network.empty() ? "" : "," + network)}, R"(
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
                                            "\\\\?\\UNC\\evil.example\\a.png", "C:a.png"});
    CHECK(shown == Sources(8));
    CHECK(f.Times("[share] ui: image not shown, an https address or a file of this PC is expected") == 1);
}

TEST_CASE(Images_ACoverOfALibraryKeptOnANetworkDriveShows) {
    Fixture f;
    f.host.libraryFile = "//nas/music/Apple Music/Library.musicdb";
    const Sources shown = f.Shown("nas", {"//nas/music/Apple Music/artwork/1.jpeg", "//nas/music/Apple Music/other/1.jpeg"});
    CHECK((shown == Sources{"//nas/music/Apple Music/artwork/1.jpeg", ""}));
}

TEST_CASE(Images_TheMarketplaceShowsThePreviewsOfItsCatalogs) {
    Fixture f;
    f.host.settings["catalog.url"] = "https://catalog.example.org/catalog.json";
    const Sources shown = f.Shown("marketplace", {"https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/a.jpg",
                                                  "https://catalog.example.org/a.jpg", "https://evil.example/a.jpg"});
    CHECK((shown == Sources{"https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/a.jpg",
                            "https://catalog.example.org/a.jpg", ""}));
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
