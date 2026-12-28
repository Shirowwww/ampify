#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "../../src/core/base/settings.hpp"
#include "../../src/core/base/text_util.hpp"
#include "../../src/core/kit/kit_layout.hpp"
#include "../../src/core/kit/program_files.hpp"
#include "../../src/core/natives/kit.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

std::string ReadAll(const fs::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE(KitLayout_AnUpdateLeavesOldCopiesAndTheTextFilesOfItsPackage) {
    // What `ampify update --apply` leaves in the install folder, and the uninstaller then removes.
    CHECK(ampify::IsUpdateLeftover("ampify.exe.old"));
    CHECK(ampify::IsUpdateLeftover("ampify_launcher.exe.1.old"));
    CHECK(ampify::IsUpdateLeftover("ampify_kernel.dll.last.old"));
    CHECK(ampify::IsUpdateLeftover("ampify_kernel.dll.new"));  // the PC went off during the copy
    CHECK(ampify::IsUpdateLeftover("AMPIFY_SETUP.EXE.OLD"));
    CHECK(ampify::IsUpdateLeftover("BUILD_INFO.txt"));
    CHECK(ampify::IsUpdateLeftover("README.txt"));
    CHECK(ampify::IsUpdateLeftover("SHA256SUMS.txt"));
    // Nothing else of the folder: not the programs, not a file of the user's.
    CHECK(!ampify::IsUpdateLeftover("ampify.exe"));
    CHECK(!ampify::IsUpdateLeftover("ampify_kernel.dll"));
    CHECK(!ampify::IsUpdateLeftover("notes.txt"));
    CHECK(!ampify::IsUpdateLeftover("old"));
    CHECK(!ampify::IsUpdateLeftover(".old"));
    CHECK(!ampify::IsUpdateLeftover("folder.old.txt"));
    CHECK(!ampify::IsUpdateLeftover(""));
}

TEST_CASE(KitLayout_OnlyTheDataFolderCanBeRemovedWholesale) {
    CHECK(ampify::IsKitDataFolder("C:\\Users\\Sam\\Ampify"));
    CHECK(ampify::IsKitDataFolder("C:\\Users\\Sam\\Ampify\\"));
    CHECK(ampify::IsKitDataFolder("C:/Users/User/ampify"));

    // The parent folder, a subfolder, or a folder with a similar name must never pass.
    CHECK(!ampify::IsKitDataFolder("C:\\Users\\Sam"));
    CHECK(!ampify::IsKitDataFolder("C:\\Users\\Sam\\Ampify\\logs"));
    CHECK(!ampify::IsKitDataFolder("C:\\Users\\Sam\\AmpifyOld"));
    CHECK(!ampify::IsKitDataFolder("C:\\"));
    CHECK(!ampify::IsKitDataFolder(""));
}

TEST_CASE(KitLayout_TheMarketplaceAndThePlaybackGuardShipWithTheKit) {
    CHECK(ampify::IsBundledElement("apps", "marketplace"));
    CHECK(ampify::IsBundledElement("extensions", "playback-guard"));
    // The catalog delivers and updates Ampify's other elements.
    CHECK(!ampify::IsBundledElement("extensions", "now-playing"));
    CHECK(!ampify::IsBundledElement("extensions", "song-panel"));
    CHECK(!ampify::IsBundledElement("extensions", "hover-time"));
    CHECK(!ampify::IsBundledElement("extensions", "automix"));
    // A community element, or a bundled id in another folder, is not one of them.
    CHECK(!ampify::IsBundledElement("apps", "lyrics"));
    CHECK(!ampify::IsBundledElement("extensions", "marketplace"));
    CHECK(!ampify::IsBundledElement("themes", "now-playing"));
}

TEST_CASE(KitLayout_OnlyTheMarketplaceIsFirstParty) {
    CHECK(ampify::IsFirstParty("marketplace"));
    CHECK(!ampify::IsFirstParty("now-playing"));
    CHECK(!ampify::IsFirstParty("atmos-leveler"));
    CHECK(!ampify::IsFirstParty("community-thing"));
}

TEST_CASE(KitLayout_TheAtmosLevelerIsBuiltInStartsOffAndShipsNoFolder) {
    CHECK(ampify::IsBuiltInExtension("atmos-leveler"));
    CHECK(!ampify::IsBuiltInExtension("now-playing"));
    CHECK(!ampify::IsBuiltInExtension("marketplace"));
    CHECK(!ampify::IsBundledElement("extensions", "atmos-leveler"));
    CHECK(!ampify::IsOnByDefault("extensions", "atmos-leveler"));
    CHECK(ampify::BundledElements().size() == 2);
}

TEST_CASE(KitLayout_TheCatalogElementsThatStartOnAreInstalledAtTheFirstStart) {
    std::vector<ampify::ElementRef> starters = ampify::CatalogStarters();
    std::vector<std::string> ids;
    for (const ampify::ElementRef& element : starters) {
        CHECK(element.kind == ampify::ElementKind::Extension);
        ids.push_back(element.id);
    }
    // Song panel and AutoMix are off by default: the Marketplace offers them, nothing installs them.
    CHECK((ids == std::vector<std::string>{"now-playing", "hover-time"}));
}

TEST_CASE(KitLayout_TheBundledElementsShipTurnedOn) {
    CHECK(ampify::IsOnByDefault("apps", "marketplace"));
    CHECK(ampify::IsOnByDefault("extensions", "now-playing"));
    CHECK(ampify::IsOnByDefault("extensions", "playback-guard"));  // off until 1.3.0
    CHECK(!ampify::IsOnByDefault("extensions", "song-panel"));  // off from 1.3.3: one button too many by default
    CHECK(ampify::IsOnByDefault("extensions", "hover-time"));
    CHECK(!ampify::IsOnByDefault("extensions", "automix"));  // it changes how every song ends: the user turns it on
    CHECK(!ampify::IsOnByDefault("extensions", "community-thing"));
}

TEST_CASE(KitLayout_InstallReplacesTheBundledElementsWithThePackagedOnes) {
    ampify::test::ScratchDir root("bundled-install");
    fs::path package = root / "package";
    fs::path kit = root / "kit";
    for (std::string_view element : ampify::BundledElements()) {
        fs::create_directories(package / "examples" / fs::path(element));
        std::ofstream(package / "examples" / fs::path(element) / "manifest.json") << "{}";
        std::ofstream(package / "examples" / fs::path(element) / "main.js") << "new";
    }
    // An older Marketplace: its main.js differs, and it has a file the new one dropped.
    fs::create_directories(kit / "apps" / "marketplace");
    std::ofstream(kit / "apps" / "marketplace" / "main.js") << "old";
    std::ofstream(kit / "apps" / "marketplace" / "dropped.js") << "old";

    CHECK(ampify::InstallBundledElements(package, kit).empty());
    CHECK(ReadAll(kit / "apps" / "marketplace" / "main.js") == "new");
    CHECK(!fs::exists(kit / "apps" / "marketplace" / "dropped.js"));
    CHECK(ReadAll(kit / "extensions" / "playback-guard" / "main.js") == "new");  // a first install gets it too
    CHECK(!fs::exists(kit / "extensions" / "now-playing"));  // the catalog's, installed at the first start
}

#ifdef _WIN32
TEST_CASE(KitLayout_ABundledElementThatCannotBeCopiedStaysAsItWas) {
    ampify::test::ScratchDir root("bundled-half");
    const fs::path package = root / "package";
    const fs::path kit = root / "kit";
    for (std::string_view element : ampify::BundledElements()) {
        ampify::test::WriteFile(package / "examples" / fs::path(element) / "manifest.json", "{}");
        ampify::test::WriteFile(package / "examples" / fs::path(element) / "main.js", "new");
        ampify::test::WriteFile(kit / fs::path(element) / "manifest.json", "{}");
        ampify::test::WriteFile(kit / fs::path(element) / "main.js", "old");
    }
    std::vector<std::string> failures;
    {
        // The copy stops half way, as on a full disk: another program keeps this file to itself.
        const fs::path source = package / "examples" / "apps" / "marketplace" / "main.js";
        HANDLE held = CreateFileW(source.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        REQUIRE(held != INVALID_HANDLE_VALUE);
        failures = ampify::InstallBundledElements(package, kit);
        CloseHandle(held);
    }
    CHECK(failures.size() == 1 && failures[0].rfind("apps/marketplace: ", 0) == 0);
    CHECK(ReadAll(kit / "apps" / "marketplace" / "manifest.json") == "{}");
    CHECK(ReadAll(kit / "apps" / "marketplace" / "main.js") == "old");
    CHECK(ReadAll(kit / "extensions" / "playback-guard" / "main.js") == "new");
    CHECK(std::distance(fs::directory_iterator(kit / "apps"), {}) == 1);  // no half copy left beside it
}
#endif

TEST_CASE(KitLayout_ABundledElementMissingFromThePackageIsReportedAndKept) {
    ampify::test::ScratchDir root("bundled-missing");
    fs::create_directories(root / "package");  // a build folder: no examples
    fs::create_directories(root / "kit" / "apps" / "marketplace");
    std::ofstream(root / "kit" / "apps" / "marketplace" / "main.js") << "old";

    std::vector<std::string> failures = ampify::InstallBundledElements(root / "package", root / "kit");
    CHECK(failures.size() == ampify::BundledElements().size());
    CHECK(!failures.empty() && failures[0] == "apps/marketplace: not in the package");
    CHECK(ReadAll(root / "kit" / "apps" / "marketplace" / "main.js") == "old");
}

TEST_CASE(KitLayout_TheInstallFolderIsAddedToThePathOnce) {
    CHECK(ampify::PathWithFolder("", "C:\\A") == "C:\\A");
    CHECK(ampify::PathWithFolder("C:\\Windows;C:\\Tools", "C:\\A") == "C:\\Windows;C:\\Tools;C:\\A");
    // Already there, whatever the case or a trailing separator: the Path is left as it was.
    CHECK(ampify::PathWithFolder("C:\\Windows;c:\\a\\;C:\\Tools", "C:\\A") == "C:\\Windows;c:\\a\\;C:\\Tools");
    // Empty entries are not kept.
    CHECK(ampify::PathWithFolder("C:\\Windows;;", "C:\\A") == "C:\\Windows;C:\\A");
}

TEST_CASE(KitLayout_TheInstallFolderLeavesThePathAndNothingElse) {
    CHECK(ampify::PathWithoutFolder("C:\\Windows;C:\\A;C:\\Tools", "C:\\A") == "C:\\Windows;C:\\Tools");
    CHECK(ampify::PathWithoutFolder("C:\\a\\;C:\\Windows;C:\\A", "C:\\A") == "C:\\Windows");
    CHECK(ampify::PathWithoutFolder("C:\\Windows;C:\\AB", "C:\\A") == "C:\\Windows;C:\\AB");
    CHECK(ampify::PathWithoutFolder("C:\\A", "C:\\A").empty());
}
TEST_CASE(KitCommands_TheMarketplaceCanInstallRemoveAndChoose) {
    CHECK(ampify::IsKitCommandAllowed({"install", "spinning-artwork"}));
    CHECK(ampify::IsKitCommandAllowed({"remove", "spinning-artwork", "--yes"}));
    CHECK(ampify::IsKitCommandAllowed({"theme", "set", "glass", "--scheme", "Dark"}));
    CHECK(ampify::IsKitCommandAllowed({"list", "--json"}));
    CHECK(ampify::IsKitCommandAllowed({"market"}));
}

TEST_CASE(KitCommands_AnUpdateNeedsAnElementId) {
    // `update` alone would update Ampify itself: a page may only update one element.
    CHECK(!ampify::IsKitCommandAllowed({"update"}));
    CHECK(!ampify::IsKitCommandAllowed({"update", "--apply"}));
    CHECK(ampify::IsKitCommandAllowed({"update", "glass"}));
}

TEST_CASE(KitCommands_OnlyKnownCommandsPass) {
    CHECK(!ampify::IsKitCommandAllowed({}));
    CHECK(!ampify::IsKitCommandAllowed({"restore"}));
    CHECK(!ampify::IsKitCommandAllowed({"backup"}));
    CHECK(!ampify::IsKitCommandAllowed({"Install", "glass"}));
}

TEST_CASE(KitCommands_KitFolderOptionsStayOutOfAPage) {
    CHECK(!ampify::IsKitCommandAllowed({"list", "--kit-dir", "C:\\Other"}));
    CHECK(!ampify::IsKitCommandAllowed({"install", "glass", "--catalog", "https://example.com/c.json"}));
    CHECK(!ampify::IsKitCommandAllowed({"list", "--install-dir=C:\\Other"}));
}

TEST_CASE(KitCommands_ATextSettingCanBeEmptied) {
    CHECK(ampify::IsKitCommandAllowed({"settings", "extension", "discord-presence", "button-url", ""}));
    CHECK(!ampify::IsKitCommandAllowed({"settings", "extension", "discord-presence", "", "x"}));
    CHECK(!ampify::IsKitCommandAllowed({"config", "extensions.discord-presence.enabled", "", "", ""}));
}

TEST_CASE(KitCommands_SizeLimitsAreEnforced) {
    CHECK(ampify::IsKitCommandAllowed({"list", "a", "b", "c", "d", "e", "f", "g"}));       // 8 arguments: the most
    CHECK(!ampify::IsKitCommandAllowed({"list", "a", "b", "c", "d", "e", "f", "g", "h"}));  // 9: refused
    CHECK(!ampify::IsKitCommandAllowed({"list", ""}));                                   // empty argument
    CHECK(ampify::IsKitCommandAllowed({"list", std::string(200, 'x')}));
    CHECK(!ampify::IsKitCommandAllowed({"list", std::string(201, 'x')}));
}

namespace {

using ampify::test::ScratchDir;

void Put(const std::filesystem::path& file, const std::string& text) {
    std::ofstream(file, std::ios::binary) << text;
}

std::string TextOf(const std::filesystem::path& file) { return ampify::ReadWholeFile(file).value_or("(missing)"); }

std::size_t FilesIn(const std::filesystem::path& folder) {
    return static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator(folder), {}));
}

}  // namespace

TEST_CASE(ProgramFiles_TheInstallerAlsoReplacesTheTextFilesOfThePackage) {
    ScratchDir package("package"), installed("installed");
    for (std::string_view name : ampify::InstalledFiles()) Put(package.path() / name, "new");
    for (std::string_view name : ampify::PackageTextFiles()) {
        Put(package.path() / name, "new");
        Put(installed.path() / name, "old");
    }

    CHECK(ampify::ReplaceProgramFiles(ampify::FilesToInstall(package.path(), installed.path())).empty());
    CHECK(TextOf(installed.path() / "ampify.exe") == "new");
    CHECK(TextOf(installed.path() / "BUILD_INFO.txt") == "new");
    CHECK(TextOf(installed.path() / "SHA256SUMS.txt") == "new");

    // A build folder has no text files, and the installed copy that repairs itself has nothing to copy.
    std::filesystem::remove(package.path() / "BUILD_INFO.txt");
    CHECK(ampify::FilesToInstall(package.path(), installed.path()).size() == 6);
    CHECK(ampify::FilesToInstall(installed.path(), installed.path()).empty());
}

TEST_CASE(ProgramFiles_AreReplacedAndTheOldOnesKept) {
    ScratchDir staged("staged"), installed("installed");
    Put(staged.path() / "a.exe", "new a");
    Put(staged.path() / "b.dll", "new b");
    Put(installed.path() / "a.exe", "old a");

    const std::string stopped = ampify::ReplaceProgramFiles({{staged.path() / "a.exe", installed.path() / "a.exe"},
                                                             {staged.path() / "b.dll", installed.path() / "b.dll"}});
    CHECK(stopped.empty());
    CHECK(TextOf(installed.path() / "a.exe") == "new a");
    CHECK(TextOf(installed.path() / "a.exe.old") == "old a");
    CHECK(TextOf(installed.path() / "b.dll") == "new b");
    CHECK(FilesIn(installed.path()) == 3);
}

TEST_CASE(ProgramFiles_StayAsTheyWereWhenOneCannotBeCopied) {
    ScratchDir staged("staged"), installed("installed");
    Put(staged.path() / "a.exe", "new a");
    Put(installed.path() / "a.exe", "old a");
    Put(installed.path() / "b.dll", "old b");

    const std::string stopped = ampify::ReplaceProgramFiles({{staged.path() / "a.exe", installed.path() / "a.exe"},
                                                             {staged.path() / "missing.dll", installed.path() / "b.dll"}});
    CHECK(!stopped.empty());
    CHECK(TextOf(installed.path() / "a.exe") == "old a");
    CHECK(TextOf(installed.path() / "b.dll") == "old b");
    CHECK(FilesIn(installed.path()) == 2);
}

#ifdef _WIN32
TEST_CASE(ProgramFiles_ArePutBackWhenOneCannotBeReplaced) {
    ScratchDir staged("staged"), installed("installed");
    Put(staged.path() / "a.exe", "new a");
    Put(staged.path() / "b.dll", "new b");
    Put(installed.path() / "a.exe", "old a");
    Put(installed.path() / "b.dll", "old b");
    std::string stopped;
    {
        std::ifstream held(installed.path() / "b.dll");  // open without the right to rename it, as an antivirus does
        stopped = ampify::ReplaceProgramFiles({{staged.path() / "a.exe", installed.path() / "a.exe"},
                                               {staged.path() / "b.dll", installed.path() / "b.dll"}});
    }
    CHECK(!stopped.empty());
    CHECK(TextOf(installed.path() / "a.exe") == "old a");
    CHECK(TextOf(installed.path() / "b.dll") == "old b");
    CHECK(FilesIn(installed.path()) == 2);
}
#endif

TEST_CASE(Settings_ReadPastAnEndOfFileCharacter) {
    ScratchDir folder("settings");
    const std::filesystem::path file = folder.path() / "settings.txt";
    Put(file, "extensions.a.text = one\x1atwo\r\ntheme.active = glass\r\n");
    ampify::Settings settings;
    CHECK(settings.Load(file));
    CHECK(settings.GetString("theme.active", "") == "glass");
}
