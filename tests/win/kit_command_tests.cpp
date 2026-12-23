// Windows only: what Ampify.kit.run reads from ampify.exe.
#include <windows.h>

#include <string>
#include <thread>

#include "../../src/win/system/kit_command.hpp"
#include "../test.hpp"

namespace {

std::string SendAndRead(const std::string& sent, bool& complete) {
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, nullptr, 0)) return "no pipe";
    std::thread writer([&sent, write] {
        DWORD written = 0;
        WriteFile(write, sent.data(), static_cast<DWORD>(sent.size()), &written, nullptr);
        CloseHandle(write);
    });
    std::string text = ampify::win::ReadCommandOutput(read, complete);
    writer.join();
    CloseHandle(read);
    return text;
}

}  // namespace

TEST_CASE(KitCommand_ReadsTheMarketplaceOfManyElementsWhole) {
    std::string sent(400 * 1024, 'x');
    sent.back() = '}';
    bool complete = false;
    CHECK(SendAndRead(sent, complete) == sent);
    CHECK(complete);
}

TEST_CASE(KitCommand_TellsAnAnswerCutShort) {
    bool complete = true;
    std::string text = SendAndRead(std::string(ampify::win::kMaxOutputBytes + 1, 'x'), complete);
    CHECK(!complete);
    CHECK(text.size() <= ampify::win::kMaxOutputBytes);
}
