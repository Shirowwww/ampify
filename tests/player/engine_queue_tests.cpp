#include "../../src/core/player/engine_queue.hpp"

#include "../../src/core/airplay/plist.hpp"
#include "../test.hpp"

namespace {

using ampify::airplay::Plist;

std::string Hex(const Plist& list) {
    std::string text;
    for (const char character : ampify::airplay::EncodePlist(list)) {
        char digits[3];
        std::snprintf(digits, sizeof digits, "%02X", static_cast<unsigned char>(character));
        text += digits;
    }
    return text;
}

Plist Entry(int64_t id, const char* title, double seconds, const char* adamId) {
    return Plist::Dict({{"pqiID", Plist::Int(id)}, {"line1", Plist::String(title)},
                        {"line2", Plist::String("Kendrick Lamar \xE2\x80\x94 DAMN.")}, {"duration", Plist::Real(seconds)},
                        {"descriptor", Plist::Dict({{"identifiers", Plist::Dict({{"storeAdamID", Plist::String(adamId)}})}})}});
}

Plist Section(const char* kind, std::vector<Plist> items) {
    return Plist::Dict({{"kind", Plist::String(kind)}, {"items", Plist::Array(std::move(items))}});
}

Plist QueueAnswer(int64_t error) {
    std::vector<Plist> sections = {Section("current", {Entry(1, "BLOOD.", 118.1, "1440881736")}),
                                   Section("manual", {Entry(2, "HUMBLE.", 177, "1440881684")}),
                                   Section("AutoPlay", {Entry(3, "A file", 0, "0"), Plist::Dict({})})};
    return Plist::Dict({{"err", Plist::Int(error)},
                        {"responseDict", Plist::Dict({{"Sections", Plist::Array(std::move(sections))}})}});
}

}  // namespace

TEST_CASE(EngineQueue_ReadsTheEntriesInApplesOrder) {
    const auto entries = ampify::QueueInAnswer(Hex(QueueAnswer(0)));
    CHECK(entries && entries->size() == 3);
    if (!entries || entries->size() != 3) return;
    const ampify::QueueItem playing = ampify::QueueItemFromAmp((*entries)[0]);
    CHECK(playing.id == "1" && playing.title == "BLOOD." && playing.artist == "Kendrick Lamar" && playing.album == "DAMN.");
    CHECK(playing.durationMs == 118100 && playing.section == ampify::QueueSection::Current);
    CHECK((*entries)[1].catalogId == "1440881684");
    CHECK(ampify::QueueItemFromAmp((*entries)[1]).section == ampify::QueueSection::NextAdded);
    CHECK((*entries)[2].catalogId.empty());
}

TEST_CASE(EngineQueue_KnowsAFileOfOnesOwnByItsLibraryId) {
    const std::string itemId = "DBID:0x1-PID:0xce79c44b65f9d11f-PPID:0x5-PIPID:0x6-IKIND:eSong";
    Plist file = Plist::Dict({{"pqiID", Plist::Int(4)}, {"line1", Plist::String("A file")},
                              {"descriptor", Plist::Dict({{"identifiers", Plist::Dict({{"libraryItemID", Plist::String(itemId)}})}})}});
    const auto entries = ampify::QueueInAnswer(Hex(Plist::Dict({{"err", Plist::Int(0)},
        {"responseDict", Plist::Dict({{"Sections", Plist::Array({Section("current", {std::move(file)})})}})}})));
    CHECK(entries && entries->size() == 1);
    if (!entries || entries->size() != 1) return;
    CHECK((*entries)[0].catalogId.empty());
    CHECK(ampify::QueueItemFromAmp((*entries)[0]).libraryId == "CE79C44B65F9D11F");
}

TEST_CASE(EngineQueue_AnErrorOrAnotherTextIsNoQueue) {
    CHECK(!ampify::QueueInAnswer(Hex(QueueAnswer(-50))));
    CHECK(!ampify::QueueInAnswer("not hexadecimal"));
    CHECK(!ampify::QueueInAnswer(""));
    CHECK(ampify::IsCommandDone(Hex(Plist::Dict({{"err", Plist::Int(0)}}))));
    CHECK(!ampify::IsCommandDone(Hex(Plist::Dict({{"err", Plist::Int(9039)}}))));
}
