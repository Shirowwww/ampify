#include <windows.h>

#include "../../src/core/airplay/pairing_store.hpp"
#include "../support.hpp"
#include "../test.hpp"

using ampify::airplay::PairingStore;

TEST_CASE(AirPlay_APairingMadeWhileItsFileIsHeldIsKept) {
    const ampify::test::ScratchDir folder("airplay-pairings");
    const std::filesystem::path file = folder / "airplay-pairings.json";
    PairingStore store(file);
    store.Add("bedroom", "one");

    // An antivirus or a backup program reads the file as the user types the code of a second Apple TV.
    const HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    store.Add("living-room", "two");
    CHECK(store.All().at("living-room") == "two");  // it connects at once
    CloseHandle(held);

    store.Save();
    const auto kept = PairingStore(file).All();
    CHECK(kept.size() == 2 && kept.at("bedroom") == "one" && kept.at("living-room") == "two");
}
