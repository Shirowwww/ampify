// Windows only: what KitWatch (src/win/system/kit_watch.*) counts as a change in the kit.
#include <chrono>
#include <fstream>
#include <thread>

#include "../../src/win/system/kit_watch.hpp"
#include "../support.hpp"
#include "../test.hpp"

using ampify::test::ScratchDir;
using ampify::win::KitWatch;

namespace {

// Windows signals a change a moment after the write: looked at for up to a minute, for a busy PC.
bool MovedSoon(KitWatch& watch) {
    for (int look = 0; look < 3000; look++) {
        if (watch.Moved()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

}  // namespace

TEST_CASE(KitWatch_AMissingFolderIsNoChange) {
    ScratchDir kit("kit-watch-missing");
    std::filesystem::create_directories(kit / "themes");
    KitWatch watch(kit, {"themes", "snippets"});

    CHECK(watch.Moved());  // the first look reads everything
    // snippets\ does not exist: it used to count as a change at every look, a reload four times a second.
    CHECK(!watch.Moved());
    CHECK(!watch.Moved());
}

TEST_CASE(KitWatch_AFolderThatAppearsIsAChangeThenWatched) {
    ScratchDir kit("kit-watch-appears");
    KitWatch watch(kit, {"snippets"});
    CHECK(watch.Moved());
    CHECK(!watch.Moved());

    std::filesystem::create_directories(kit / "snippets");
    CHECK(MovedSoon(watch));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    for (int look = 0; look < 5 && watch.Moved(); look++) {  // the root's watch and the folder's own, once each
    }
    CHECK(!watch.Moved());

    std::ofstream(kit / "snippets" / "user.css") << ".sidebar { opacity: 0.5; }\n";
    CHECK(MovedSoon(watch));  // a file written inside the folder now watched
}
