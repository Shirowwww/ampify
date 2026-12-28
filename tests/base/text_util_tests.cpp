// The small routines everything shares (src/core/base/text_util.*): UTF-8, numbers, versions and the atomic file write.

#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../src/core/base/settings.hpp"
#include "../../src/core/base/shared_file.hpp"
#include "../../src/core/base/text_util.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

fs::path Scratch(const std::string& name) {
    fs::path dir = fs::temp_directory_path() / "ampify-tests" / ("text-util-" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

size_t FilesIn(const fs::path& folder) {
    return static_cast<size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
}

// The two number formatters this one replaced, kept here as the oracle of the corpus below.
std::string OldJsonNumber(double value) {
    char buffer[32];
    if (std::floor(value) == value && std::fabs(value) < 9e15) {
        std::snprintf(buffer, sizeof buffer, "%lld", static_cast<long long>(value));
    } else {
        *std::to_chars(buffer, buffer + sizeof buffer - 1, value).ptr = '\0';
    }
    return buffer;
}

std::string OldManifestNumber(double value) {
    char buffer[32];
    auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, value);
    return error == std::errc() ? std::string(buffer, end) : std::to_string(value);
}

// The release comparison this one replaced.
std::vector<std::uint64_t> OldNumericParts(std::string_view version) {
    if (!version.empty() && (version.front() == 'v' || version.front() == 'V')) version.remove_prefix(1);
    std::vector<std::uint64_t> parts;
    std::uint64_t current = 0;
    bool any = false;
    for (char c : version) {
        if (c >= '0' && c <= '9') {
            current = current * 10 + static_cast<std::uint64_t>(c - '0');
            any = true;
        } else {
            parts.push_back(current);
            current = 0;
            any = false;
        }
    }
    if (any || version.empty() || version.back() == '.') parts.push_back(current);
    return parts;
}

int OldCompare(std::string_view left, std::string_view right) {
    std::vector<std::uint64_t> a = OldNumericParts(left);
    std::vector<std::uint64_t> b = OldNumericParts(right);
    size_t count = a.size() > b.size() ? a.size() : b.size();
    for (size_t i = 0; i < count; i++) {
        std::uint64_t x = i < a.size() ? a[i] : 0;
        std::uint64_t y = i < b.size() ? b[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

}  // namespace

TEST_CASE(TextUtil_PathToUtf8KeepsLettersBeyondAscii) {
    const std::string text = "Users/José/한글/settings.txt";
    const std::filesystem::path path = ampify::Utf8ToPath(text);
    CHECK(ampify::PathToUtf8(path) == text);
    CHECK(ampify::Utf8ToPath(ampify::PathToUtf8(path)) == path);
    CHECK(ampify::GenericPathToUtf8(ampify::Utf8ToPath("José") / ampify::Utf8ToPath("한글")) == "José/한글");
}

#ifdef _WIN32
// Windows takes any 16-bit units in a file name, half a surrogate pair included: a theme folder named so ended the app.
TEST_CASE(TextUtil_PathToUtf8TakesAnyWindowsFileName) {
    const std::filesystem::path broken(L"a\xD83Cz\xDFB5/b\xD83C");
    CHECK(ampify::GenericPathToUtf8(broken) == "a\xEF\xBF\xBDz\xEF\xBF\xBD/b\xEF\xBF\xBD");
    CHECK(ampify::PathToUtf8(std::filesystem::path(L"\xD83C\xDFB5")) == "\xF0\x9F\x8E\xB5");
}
#endif

TEST_CASE(TextUtil_IsUtf8RefusesWhatWindowsCannotConvert) {
    CHECK(ampify::IsUtf8(""));
    CHECK(ampify::IsUtf8("plain"));
    CHECK(ampify::IsUtf8("José 한글 \xF0\x9F\x8E\xB5"));
    CHECK(!ampify::IsUtf8("\xB9\xE8.png"));      // 배 in code page 949
    CHECK(!ampify::IsUtf8("caf\xE9"));           // é in code page 1252
    CHECK(!ampify::IsUtf8("\xC0\xAF"));          // an overlong '/'
    CHECK(!ampify::IsUtf8("\xED\xA0\x80"));      // a surrogate
    CHECK(!ampify::IsUtf8("\xF4\x90\x80\x80"));  // above U+10FFFF
    CHECK(!ampify::IsUtf8("\xEA\xB0"));          // cut short
    CHECK(!ampify::IsUtf8("\x80"));
}

// Text from a file may be in any encoding: on Windows a path from it names no file, and never throws; elsewhere a file
// name is bytes.
TEST_CASE(TextUtil_Utf8ToPathTakesBytesBeyondUtf8) {
#ifdef _WIN32
    CHECK(ampify::PathToUtf8(ampify::Utf8ToPath("a\xB9\xE8" "b")) == "a\xEF\xBF\xBD\xEF\xBF\xBD" "b");
    CHECK(ampify::PathToUtf8(ampify::Utf8ToPath("caf\xE9")) == "caf\xEF\xBF\xBD");
#else
    CHECK(ampify::PathToUtf8(ampify::Utf8ToPath("caf\xE9")) == "caf\xE9");
#endif
    CHECK(ampify::PathToUtf8(ampify::Utf8ToPath("한글")) == "한글");
}

TEST_CASE(TextUtil_ShortestNumberTextKeepsTheTextOfBothOldFormatters) {
    const double corpus[] = {0,       1,      -1,       12,      12.5,   0.5,     0.72,   0.1,     1.5e-7,
                             100000,  1e6,    123456789, 8999999999999999.0,      1e15 - 1, -42,   -0.25, 3.14159, 1e-5,
                             65535,   0.001,  1e20,     1.25e300, 2.5e-300, 9e15,   -9e15,  32,     0.333333333333333};
    for (double value : corpus) {
        CHECK(ampify::ShortestNumberText(value) == OldJsonNumber(value));
        if (std::fabs(value) < 1e15 && std::floor(value) != value) CHECK(ampify::ShortestNumberText(value) == OldManifestNumber(value));
    }
    // The manifest used to write whole numbers through to_chars: the ones a setting can hold read the same.
    for (double value : {0.0, 1.0, 5.0, 12.0, 100.0, 255.0, 1000.0, 99999.0, -7.0}) {
        CHECK(ampify::ShortestNumberText(value) == OldManifestNumber(value));
    }
    CHECK(ampify::ShortestNumberText(0.72) == "0.72");
    CHECK(ampify::ShortestNumberText(-0.0) == "0");
}

TEST_CASE(TextUtil_RoundToStepDropsTheSlidersNoise) {
    CHECK(ampify::ShortestNumberText(ampify::RoundToStep(0.32900000000000007, 0.0095)) == "0.329");
    CHECK(ampify::ShortestNumberText(ampify::RoundToStep(0.30000000000000004, 0.01)) == "0.3");
    CHECK(ampify::ShortestNumberText(ampify::RoundToStep(42.000000001, 1)) == "42");
    CHECK(ampify::ShortestNumberText(ampify::RoundToStep(1.5, 0.1)) == "1.5");
    CHECK(ampify::RoundToStep(0.123456, 0) == 0.123456);  // no step: as it is
}

TEST_CASE(TextUtil_CompareDottedVersionsAgreesWithTheReleaseComparison) {
    const char* corpus[] = {"0.10.0", "0.9.0", "v1.2.3", "1.2.3", "1.2", "1.2.0", "0.1.0", "0.2.0", "1.1.1", "1.10.0",
                            "1.9.0",  "V2.0",  "",      "1.",    ".1",  "1..2",  "1.2-rc1", "10.0.0", "9.99.99"};
    for (const char* a : corpus) {
        for (const char* b : corpus) CHECK(ampify::CompareDottedVersions(a, b) == OldCompare(a, b));
    }
    CHECK(ampify::CompareDottedVersions("1.1792.39682.0", "1.1540.23042.0") > 0);
    CHECK(ampify::CompareDottedVersions("1.2", "1.2.0.0") == 0);
}

TEST_CASE(TextUtil_IsSettingKeyKeepsTheManifestForm) {
    const std::string longest(32, 'k');
    const std::string tooLong(33, 'k');
    for (std::string_view key : {std::string_view("hide-radio"), std::string_view("a"), std::string_view("0"),
                                 std::string_view("x-"), std::string_view(longest)}) {
        CHECK(ampify::IsSettingKey(key));
    }
    for (std::string_view key : {std::string_view(""), std::string_view("-a"), std::string_view("Hide"),
                                 std::string_view("a_b"), std::string_view("a b"), std::string_view(tooLong)}) {
        CHECK(!ampify::IsSettingKey(key));
    }
}

TEST_CASE(TextUtil_AppendUtf8WritesOneToFourBytes) {
    std::string out;
    ampify::AppendUtf8(out, 'A');
    ampify::AppendUtf8(out, 0xE9);
    ampify::AppendUtf8(out, 0x20AC);
    ampify::AppendUtf8(out, 0x1F3B5);
    CHECK(out == "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x8E\xB5");
}

TEST_CASE(TextUtil_ClipUtf8NeverCutsInsideACharacter) {
    const std::string text = "ab\xE2\x82\xAC" "cd";  // the euro sign takes bytes 2, 3 and 4
    CHECK(ampify::ClipUtf8(text, 100) == text);
    CHECK(ampify::ClipUtf8(text, 7) == text);
    CHECK(ampify::ClipUtf8(text, 6) == "ab\xE2\x82\xAC" "c");
    CHECK(ampify::ClipUtf8(text, 5) == "ab\xE2\x82\xAC");
    CHECK(ampify::ClipUtf8(text, 4) == "ab");   // the boundary is inside the 3-byte character
    CHECK(ampify::ClipUtf8(text, 3) == "ab");
    CHECK(ampify::ClipUtf8(text, 2) == "ab");
    CHECK(ampify::ClipUtf8(text, 1) == "a");
    CHECK(ampify::ClipUtf8(text, 0).empty());
    CHECK(ampify::ClipUtf8("\xF0\x9F\x8E\xB5", 3).empty());
}

TEST_CASE(TextUtil_Utf8ToPathReadsTheBytesAsUtf8) {
    fs::path path = ampify::Utf8ToPath("caf\xC3\xA9");
    CHECK(path.u8string() == u8"café");
}

TEST_CASE(TextUtil_WriteFileAtomicallyReplacesTheFileByteForByte) {
    fs::path file = Scratch("write") / "data.bin";
    const std::string bytes("a\nb\r\n\0c", 7);
    CHECK(ampify::WriteFileAtomically(file, "old") == ampify::WriteResult::Written);
    CHECK(ampify::WriteFileAtomically(file, bytes) == ampify::WriteResult::Written);
    CHECK(ampify::ReadWholeFile(file).value_or("") == bytes);
    CHECK(FilesIn(file.parent_path()) == 1);  // no temporary file stays behind

    CHECK(ampify::WriteFileAtomically(Scratch("write") / "missing" / "x.txt", "x") == ampify::WriteResult::CannotWrite);

    fs::path folderTarget = Scratch("write") / "taken";
    fs::create_directories(folderTarget / "inside");
    CHECK(ampify::WriteFileAtomically(folderTarget, "x") == ampify::WriteResult::CannotReplace);
    CHECK(fs::is_directory(folderTarget));
    CHECK(FilesIn(folderTarget.parent_path()) == 1);
}

// A process that ended between writing its temporary file and moving it left a file no later write replaces.
TEST_CASE(TextUtil_WriteFileAtomicallyRemovesOldLeftoversOnly) {
    fs::path folder = Scratch("write-leftovers");
    fs::path old = folder / "data.txt.999-1.tmp";
    fs::path fresh = folder / "data.txt.999-2.tmp";
    fs::path other = folder / "other.txt.999-3.tmp";
    for (const fs::path& path : {old, fresh, other}) std::ofstream(path) << "x";
    fs::last_write_time(old, fs::file_time_type::clock::now() - std::chrono::hours(1));
    fs::last_write_time(other, fs::file_time_type::clock::now() - std::chrono::hours(1));

    CHECK(ampify::WriteFileAtomically(folder / "data.txt", "new") == ampify::WriteResult::Written);

    CHECK(!fs::exists(old));
    CHECK(fs::exists(fresh));  // perhaps another writer's, still at work
    CHECK(fs::exists(other));  // another file's
}

// Regression: Windows sometimes takes 6 to 52 ms to move the new content into place, and says until then that there is no
// file. Settings read at that moment looked empty. Here the move takes 60 ms.
TEST_CASE(TextUtil_AFileBeingReplacedIsWaitedFor) {
    fs::path file = Scratch("being-replaced") / "settings.txt";
    fs::path next = ampify::TemporaryBeside(file);
    auto replaceSlowly = [&] {
        fs::remove(file);
        std::ofstream(next) << "theme = night\n";
        return std::thread([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
            fs::rename(next, file);
        });
    };

    std::thread move = replaceSlowly();
    ampify::Settings settings;
    CHECK(settings.Load(file));
    CHECK(settings.Get("theme").value_or("") == "night");
    move.join();

    move = replaceSlowly();
    CHECK(ampify::ReadWholeFile(file).has_value());
    move.join();

    move = replaceSlowly();
    CHECK(!ampify::IsMissing(file));
    move.join();
}

// A file nobody wrote is missing, also beside what a process left when it ended in the middle of a first write.
TEST_CASE(TextUtil_AFileNobodyReplacesIsMissing) {
    fs::path file = Scratch("never-written") / "settings.txt";
    CHECK(ampify::IsMissing(file));
    CHECK(!ampify::ReadWholeFile(file).has_value());
    fs::path left = ampify::TemporaryBeside(file);
    std::ofstream(left) << "x";
    fs::last_write_time(left, fs::file_time_type::clock::now() - std::chrono::minutes(1));
    CHECK(ampify::IsMissing(file));
    ampify::Settings settings;
    CHECK(settings.Load(file));  // a first start: empty settings, not a failure
}

// A reader that finds the file missing takes it for a first start and one that reads half of it loses the rest, so
// neither may happen while two writers replace it at once.
TEST_CASE(TextUtil_WriteFileAtomicallyNeverShowsAMissingOrPartFile) {
    fs::path file = Scratch("write-shared") / "data.txt";
    const std::string one(4000, 'a');
    const std::string two(9000, 'b');
    CHECK(ampify::WriteFileAtomically(file, one) == ampify::WriteResult::Written);

    constexpr int kRounds = 100;
    std::atomic<int> writers{2};
    auto write = [&](const std::string& text) {
        for (int i = 0; i < kRounds; i++) ampify::WriteFileAtomically(file, text);
        writers--;
    };
    std::thread first(write, std::cref(one));
    std::thread second(write, std::cref(two));
    int missing = 0;
    int partial = 0;
    while (writers > 0) {
        // Windows itself may not find it for a moment (shared_file.hpp): what counts is what Ampify's readers say.
        if (ampify::IsMissing(file)) missing++;
        std::optional<std::string> text = ampify::ReadWholeFile(file);
        if (!text) missing++;
        if (text && *text != one && *text != two) partial++;
    }
    first.join();
    second.join();
    CHECK(missing == 0);
    CHECK(partial == 0);
    CHECK(FilesIn(file.parent_path()) == 1);
}

TEST_CASE(TextUtil_SettingsSaveKeepsItsLineEndingsAndOrder) {
    fs::path file = Scratch("settings") / "settings.txt";
    ampify::Settings settings;
    settings.Set("b", "2");
    settings.Set("a", "1");
    CHECK(settings.Save(file.string()));
#ifdef _WIN32
    const char* end = "\r\n";
#else
    const char* end = "\n";
#endif
    std::string expected = std::string("# Ampify settings. Edit by hand if you like.") + end + "a = 1" + end + "b = 2" + end;
    CHECK(ampify::ReadWholeFile(file).value_or("") == expected);
}
