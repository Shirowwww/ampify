// The output files: the only writes an element can make, in <kit>\output\<id>\ (src/core/kit/output_files.*), through
// Ampify.fs.writeText and the permission fs.output. And the file the user picks (Ampify.fs.openText, fs.open).

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "../../src/core/extensions/manifest.hpp"
#include "../../src/core/kit/output_files.hpp"
#include "../../src/core/natives/fs.hpp"
#include "../pump.hpp"
#include "../service_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

std::string ReadText(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

}  // namespace

TEST_CASE(OutputFiles_AcceptOnlyPlainTextNames) {
    for (const char* ok : {"now-playing.txt", "a.json", "stats_2026.csv", "page.html", "x.XML", "v1.2.txt"}) {
        CHECK(ampify::IsValidOutputName(ok));
    }
    for (const char* bad : {"", "../x.txt", "dir/x.txt", "dir\\x.txt", ".hidden.txt", "x.exe", "x", "x.", "con.txt",
                            "NUL.json", "a..b.txt", "C:x.txt", "x.txt ", "é.txt"}) {
        if (ampify::IsValidOutputName(bad)) ampify::test::ReportFailure(__FILE__, __LINE__, std::string("accepted: ") + bad);
    }
    CHECK(!ampify::IsValidOutputName(std::string(61, 'a') + ".txt"));
}

TEST_CASE(OutputFiles_WriteReplaceAndLimits) {
    ampify::test::ScratchDir root("write");
    std::string error;
    CHECK(ampify::WriteOutputFile(root, "demo", "now.txt", "Title - Artist", &error));
    CHECK(ReadText(root / "demo" / "now.txt") == "Title - Artist");
    CHECK(ampify::WriteOutputFile(root, "demo", "now.txt", "Autre", &error));
    CHECK(ReadText(root / "demo" / "now.txt") == "Autre");
    CHECK(ampify::test::NoTemporaryIn(root / "demo"));

    CHECK(!ampify::WriteOutputFile(root, "demo", "../evil.txt", "x", &error));
    CHECK(!fs::exists(root / "evil.txt"));
    CHECK(!ampify::WriteOutputFile(root, "demo", "big.txt", std::string(ampify::kMaxOutputFileBytes + 1, 'a'), &error));

    for (size_t i = 1; i < ampify::kMaxOutputFilesPerElement; i++) {
        CHECK(ampify::WriteOutputFile(root, "demo", "f" + std::to_string(i) + ".txt", "x", &error));
    }
    CHECK(!ampify::WriteOutputFile(root, "demo", "one-too-many.txt", "x", &error));
    CHECK(error.find("16") != std::string::npos);
    CHECK(ampify::WriteOutputFile(root, "demo", "now.txt", "remplacer reste possible", &error));
}

TEST_CASE(FsModule_WritesOnlyInTheElementFolder) {
    ampify::test::ServiceFixture<> f;
    ampify::test::ScratchDir scratch("module");
    f.host.outputRoot = scratch;
    auto without = f.Make("fs-none", R"(try { Ampify.fs.writeText("a.txt", "x"); } catch (e) { Ampify.log("refused " + e.name); })");
    CHECK(without->Start());
    CHECK(f.Logged("refused PermissionDenied"));

    auto element = f.Make("fs-demo", R"(
        Ampify.log("written " + Ampify.fs.writeText("now-playing.txt", "Title - Artist"));
        try { Ampify.fs.writeText("../../settings.txt", "x"); } catch (e) { Ampify.log("path " + e.name); }
        try { Ampify.fs.writeText("a.txt", "x".repeat(300000)); } catch (e) { Ampify.log("size " + e.name); }
    )", R"("fs.output")");
    CHECK(element->Start());
    CHECK(f.Logged("written true"));
    CHECK(f.Logged("path TypeError"));
    CHECK(f.Logged("size RangeError"));
    CHECK(ReadText(f.host.outputRoot / "fs-demo" / "now-playing.txt") == "Title - Artist");
}

TEST_CASE(OpenedFiles_ReadAsTheTextTheyHold) {
    CHECK(ampify::TextOfFile("\xEF\xBB\xBFtitle") == "title");
    CHECK(ampify::TextOfFile("Beyonc\xC3\xA9") == "Beyonc\xC3\xA9");
    CHECK(ampify::TextOfFile(std::string("\xFF\xFE" "B\0\xE9\0", 6)) == "B\xC3\xA9");
    CHECK(ampify::TextOfFile("Beyonc\xE9 \x96 \x93Halo\x94") == "Beyonc\xC3\xA9 \xE2\x80\x93 \xE2\x80\x9CHalo\xE2\x80\x9D");
    CHECK(ampify::TextOfFile("").empty());
}

TEST_CASE(FsModule_OpensTheFileTheUserPicks) {
    ampify::test::ServiceFixture<> f;
    const auto says = [&](const std::string& id, const std::string& script, const std::string& expected,
                          const std::string& permissions = R"("fs.open")") {
        auto element = f.Make(id, script, permissions);
        return element->Start() && ampify::test::PumpUntil(*element, [&] { return f.Logged(expected); });
    };
    const std::string open = R"(Ampify.fs.openText({ types: ["csv", "json"] })
        .then((file) => Ampify.log("got " + (file && file.name + "=" + file.text)), (e) => Ampify.log("failed " + e.message));)";
    CHECK(says("closed", open, "got null"));
    CHECK(f.host.askedTypes == std::vector<std::string>({"csv", "json"}));
    f.host.pickedFile = {"liked.csv", "\xEF\xBB\xBFTrack,Artist"};
    CHECK(says("picked", open, "got liked.csv=Track,Artist"));
    f.host.openError = "the file could not be read";
    CHECK(says("unreadable", open, "failed fs.openText: the file could not be read"));
    CHECK(says("wrong", R"(Ampify.fs.openText({ types: ["../x"] }).catch((e) => Ampify.log("wrong " + e.name));)", "wrong TypeError"));
    CHECK(says("denied", R"(Ampify.fs.openText().catch((e) => Ampify.log("denied " + e.name));)", "denied PermissionDenied", ""));
}
