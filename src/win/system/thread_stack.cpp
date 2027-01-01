#include <windows.h>

#include "thread_stack.hpp"

#include <array>
#include <cstring>
#include <filesystem>

#include "win_common.hpp"

namespace ampify::win {

namespace {

constexpr std::size_t kCopiedWords = 32 * 1024;  // 256 KB from the top, well past the deepest layout passes
constexpr std::size_t kSpareWords = 1024;        // zeros after them: an unwind step that reads past its frame stays inside
constexpr int kMostFrames = 256;  // a layout pass goes some 150 deep

struct Frames {
    std::array<std::uint64_t, kMostFrames> places{};  // in the module
    std::array<HMODULE, kMostFrames> modules{};       // each held, so that none unloads before it is named
    int count = 0;
};

// The thread's registers and the words of its stack from its top on; how many, 0 when it cannot be read.
std::size_t CopyStack(HANDLE thread, std::uint64_t low, std::uint64_t high, CONTEXT& context, std::uint64_t* copy) noexcept {
    std::size_t words = 0;
    if (SuspendThread(thread) == static_cast<DWORD>(-1)) return 0;
    if (GetThreadContext(thread, &context) && context.Rsp >= low && context.Rsp < high) {
        words = (high - context.Rsp) / sizeof(std::uint64_t);
        if (words > kCopiedWords) words = kCopiedWords;
        std::memcpy(copy, reinterpret_cast<const void*>(context.Rsp), words * sizeof(std::uint64_t));
    }
    ResumeThread(thread);
    return words;
}

// Every value of the stack and of the registers that points into the stack points into the copy.
void PointIntoCopy(CONTEXT& context, std::uint64_t* copy, std::size_t words) noexcept {
    const std::uint64_t from = context.Rsp, bytes = words * sizeof(std::uint64_t);
    auto move = [&](std::uint64_t& value) {
        if (value - from < bytes) value = reinterpret_cast<std::uint64_t>(copy) + (value - from);
    };
    for (std::size_t at = 0; at < words; at++) move(copy[at]);
    for (DWORD64* held : {&context.Rbx, &context.Rbp, &context.Rsi, &context.Rdi, &context.R12, &context.R13, &context.R14,
                          &context.R15, &context.Rsp}) {
        move(*held);
    }
}

// Structured exceptions, so no object with a destructor here: a frame Windows describes wrongly ends the walk.
void Walk(CONTEXT& context, const std::uint64_t* copy, std::size_t words, Frames& frames) noexcept {
    const std::uint64_t low = reinterpret_cast<std::uint64_t>(copy), high = low + words * sizeof(std::uint64_t);
    __try {
        while (frames.count < kMostFrames && context.Rip) {
            HMODULE module = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(context.Rip), &module)) return;
            frames.modules[frames.count] = module;
            frames.places[frames.count] = context.Rip - reinterpret_cast<std::uint64_t>(module);
            frames.count++;
            DWORD64 base = 0;
            PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
            if (function) {
                void* handler = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler, &frame, nullptr);
            } else {  // a function that keeps nothing on the stack but its return address
                context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                context.Rsp += sizeof(DWORD64);
            }
            if (context.Rsp < low || context.Rsp >= high) return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

std::string NameOf(HMODULE module) {
    std::array<wchar_t, 512> path{};
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    return ToUtf8(std::filesystem::path(std::wstring_view(path.data(), length)).filename().wstring());
}

}  // namespace

std::shared_ptr<ThreadStack> ThreadStack::OfThisThread() {
    HANDLE thread = nullptr;
    constexpr DWORD kRights = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &thread, kRights, FALSE, 0)) return nullptr;
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    return std::shared_ptr<ThreadStack>(new ThreadStack(thread, low, high));
}

ThreadStack::ThreadStack(void* thread, std::uint64_t low, std::uint64_t high)
    : m_thread(thread), m_low(low), m_high(high), m_copy(kCopiedWords + kSpareWords) {}

ThreadStack::~ThreadStack() {
    CloseHandle(m_thread);
}

std::vector<StackPlace> ThreadStack::Read() {
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    const std::size_t words = CopyStack(m_thread, m_low, m_high, context, m_copy.data());
    if (words == 0) return {};
    std::fill(m_copy.begin() + static_cast<std::ptrdiff_t>(words), m_copy.end(), 0);
    PointIntoCopy(context, m_copy.data(), words);
    Frames frames;
    Walk(context, m_copy.data(), words, frames);
    std::vector<StackPlace> places;
    for (int at = 0; at < frames.count; at++) {
        places.push_back({NameOf(frames.modules[at]), frames.places[at]});
        FreeLibrary(frames.modules[at]);
    }
    return places;
}

}  // namespace ampify::win
