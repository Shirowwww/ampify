// The stack of a thread read from another one (src/win/system/thread_stack.*).

#include <windows.h>

#include <algorithm>
#include <future>
#include <thread>

#include "../../src/win/system/thread_stack.hpp"
#include "../test.hpp"

namespace {

bool Names(const std::vector<ampify::StackPlace>& places, const char* module) {
    return std::any_of(places.begin(), places.end(), [&](const ampify::StackPlace& place) { return place.module == module; });
}

}  // namespace

TEST_CASE(ThreadStack_AThreadThatWaitsShowsWhereItWaitsAndWhoCalled) {
    HANDLE release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::promise<std::shared_ptr<ampify::win::ThreadStack>> made;
    std::thread waiting([&] {
        made.set_value(ampify::win::ThreadStack::OfThisThread());
        WaitForSingleObject(release, INFINITE);
    });
    std::shared_ptr<ampify::win::ThreadStack> stack = made.get_future().get();
    REQUIRE(stack != nullptr);
    Sleep(50);  // let it reach its wait

    std::vector<ampify::StackPlace> first = stack->Read(), second = stack->Read();
    SetEvent(release);
    waiting.join();
    CloseHandle(release);

    REQUIRE(first.size() > 3);
    CHECK(first.front().module == "ntdll.dll");
    CHECK(Names(first, "ampify_tests.exe"));
    CHECK(first.back().module == "ntdll.dll");  // the start of every thread: the walk went to the end
    CHECK(first.size() == second.size());
}

TEST_CASE(ThreadStack_ABusyThreadKeepsItsWorkWhileItIsRead) {
    std::atomic<bool> stop{false};
    std::promise<std::shared_ptr<ampify::win::ThreadStack>> made;
    std::uint64_t wrong = 0;
    std::thread busy([&] {
        made.set_value(ampify::win::ThreadStack::OfThisThread());
        while (!stop) {
            std::vector<std::uint64_t> numbers(64);
            for (std::size_t at = 0; at < numbers.size(); at++) numbers[at] = at * at;
            for (std::size_t at = 0; at < numbers.size(); at++) wrong += numbers[at] != at * at;
        }
    });
    std::shared_ptr<ampify::win::ThreadStack> stack = made.get_future().get();
    REQUIRE(stack != nullptr);

    int read = 0;
    for (int at = 0; at < 500; at++) read += stack->Read().empty() ? 0 : 1;
    stop = true;
    busy.join();

    CHECK(read > 450);
    CHECK(wrong == 0);
}

TEST_CASE(ThreadStack_AThreadThatEndedGivesNothing) {
    std::shared_ptr<ampify::win::ThreadStack> stack;
    std::thread([&] { stack = ampify::win::ThreadStack::OfThisThread(); }).join();

    REQUIRE(stack != nullptr);
    CHECK(stack->Read().empty());
}
