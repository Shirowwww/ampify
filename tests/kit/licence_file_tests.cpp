// The large licence store set aside before Apple Music starts (src/core/kit/licence_file.*): never when it could cost
// someone their downloaded songs, and always by a rename.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "../../src/core/kit/licence_file.hpp"
#include "../test.hpp"

namespace fs = std::filesystem;
using ampify::DecideLicenceFile;
using ampify::Downloads;
using ampify::LicenceVerdict;

namespace {

constexpr std::chrono::milliseconds kPlenty{10000};
constexpr const char* kStore = "E84CAB70_097C.msprhw.hds";

struct Folder {
    fs::path path;
    explicit Folder(const std::string& name) : path(fs::temp_directory_path() / ("ampify-licences-" + name)) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    fs::path File(const fs::path& name, std::uintmax_t size, const std::string& text = "x") const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << text;
        fs::resize_file(path / name, size);
        return path / name;
    }
};

}  // namespace

TEST_CASE(LicenceFile_IsRenamedOnlyWhenEveryConditionIsSafe) {
    CHECK(DecideLicenceFile(true, false, true, Downloads::None) == LicenceVerdict::Rename);
    CHECK(DecideLicenceFile(false, false, true, Downloads::None) == LicenceVerdict::SettingOff);
    CHECK(DecideLicenceFile(true, true, true, Downloads::None) == LicenceVerdict::AgentRuns);
    CHECK(DecideLicenceFile(true, false, false, Downloads::None) == LicenceVerdict::Offline);
    CHECK(DecideLicenceFile(true, false, true, Downloads::Found) == LicenceVerdict::SongsDownloaded);
    CHECK(DecideLicenceFile(true, false, true, Downloads::Unknown) == LicenceVerdict::SearchTooLong);
}

TEST_CASE(LicenceFile_OnlyAStorePastTheLimitIsFound) {
    Folder folder("limit");
    fs::path store = folder.File(kStore, ampify::kLicenceFileLimit);
    folder.File("mspr.hds", ampify::kLicenceFileLimit * 2);
    folder.File(std::string(kStore) + ".old", ampify::kLicenceFileLimit * 2);
    CHECK(!ampify::LargeLicenceFile(folder.path));

    fs::resize_file(store, ampify::kLicenceFileLimit + 1);

    CHECK(ampify::LargeLicenceFile(folder.path) == store);
    CHECK(!ampify::LargeLicenceFile(folder.path / "missing"));
}

TEST_CASE(LicenceFile_DownloadedSongsAreFoundWhereverTheyAreInTheMusicFolder) {
    Folder folder("downloads");
    folder.File("Albums/One/01 Song.flac", 10);
    folder.File("Apple Music/Library.musiclibrary/artwork/1.m4p", 10);  // not a song: the library is not searched
    CHECK(ampify::FindDownloads(folder.path, kPlenty) == Downloads::None);

    folder.File("Mine/Apple Music/Artist/Album/01 Song.movpkg/root.xml", 10);

    CHECK(ampify::FindDownloads(folder.path, kPlenty) == Downloads::Found);
}

TEST_CASE(LicenceFile_AnOlderProtectedSongCountsAsADownload) {
    Folder folder("m4p");
    folder.File("Artist/Album/02 Song.M4P", 10);
    CHECK(ampify::FindDownloads(folder.path, kPlenty) == Downloads::Found);
}

TEST_CASE(LicenceFile_ANameThatIsNotValidUnicodeDoesNotStopTheSearch) {
    Folder folder("surrogate");
    folder.File(fs::path(L"A/01 Song.\xD800"), 10);
    CHECK(ampify::FindDownloads(folder.path, kPlenty) == Downloads::None);
}

TEST_CASE(LicenceFile_ASearchOutOfTimeProvesNothing) {
    Folder folder("budget");
    folder.File("Artist/Album/02 Song.flac", 10);
    CHECK(ampify::FindDownloads(folder.path, std::chrono::milliseconds(0)) == Downloads::Unknown);
    CHECK(ampify::FindDownloads(folder.path / "missing", kPlenty) == Downloads::None);
    CHECK(ampify::FindDownloads({}, kPlenty) == Downloads::Unknown);  // Windows gave no Music folder
}

TEST_CASE(LicenceFile_IsSetAsideWholeInPlaceOfAnEarlierOne) {
    Folder folder("aside");
    fs::path store = folder.File(kStore, 3, "new");
    folder.File(std::string(kStore) + ".old", 3, "old");

    CHECK(!ampify::SetLicenceFileAside(store));

    CHECK(!fs::exists(store));
    std::ifstream kept(store.string() + ".old", std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(kept), {}) == "new");
}

TEST_CASE(LicenceFile_AFileThatCannotBeRenamedIsReported) {
    Folder folder("missing");
    CHECK(static_cast<bool>(ampify::SetLicenceFileAside(folder.path / kStore)));
}
