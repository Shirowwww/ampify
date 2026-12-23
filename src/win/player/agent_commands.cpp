#include "agent_commands.hpp"

#include <windows.h>
#include <objbase.h>
#include <objidl.h>

#include <atomic>
#include <mutex>

#include "../../core/kit/apple_music.hpp"
#include "../../core/kit/version_gate.hpp"
#include "../../core/player/amp_abi.hpp"
#include "../system/hook.hpp"
#include "../system/win_common.hpp"
#include "../xaml/winrt_abi.hpp"

namespace ampify::win {

namespace {

constexpr DWORD kAnswerTimeoutMs = 3000;

using ExecCommandFn = HRESULT(STDMETHODCALLTYPE*)(void* library, HSTRING command, void** operation);
std::atomic<ExecCommandFn> g_execCommand{nullptr};

struct Connection {
    std::mutex lock;
    rt::Ref library;
};
Connection& TheConnection() {
    static Connection& connection = *new Connection;  // never destroyed: Apple's threads may still call at exit
    return connection;
}

HRESULT STDMETHODCALLTYPE ExecCommand(void* library, HSTRING command, void** operation) noexcept {
    {
        rt::Ref previous;  // released after the lock: a release may leave the process
        Connection& connection = TheConnection();
        std::lock_guard guard(connection.lock);
        if (connection.library.Get() != library) {
            previous = std::move(connection.library);
            static_cast<IUnknown*>(library)->AddRef();
            connection.library = rt::Ref(library);
        }
    }
    return g_execCommand.load()(library, command, operation);
}

// What a COM proxy is made inside of. It is only made to read the table of methods every proxy of the class shares.
struct ProxyOwner final : IUnknown {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override {
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
};

bool HookProxies(std::string& failure) {
    const std::string version = AppleMusicVersion(PackageFullName());
    if (AppVersionFamily(version) != amp::kAgentCommandFamily) {
        failure = "not possible with Apple Music " + version;
        return false;
    }
    using GetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    HMODULE proxies = LoadLibraryW(L"AMPLibraryAgent.Proxies.dll");
    const auto getClassObject =
        proxies ? reinterpret_cast<GetClassObjectFn>(GetProcAddress(proxies, "DllGetClassObject")) : nullptr;
    const GUID iid = rt::GuidOf(amp::kIidLibrary);  // the class of the proxies bears the interface's identifier
    rt::Ref factory, buffer, proxy;
    ProxyOwner owner;
    // COM makes a proxy from its table of interfaces, null until its channel is set up, which Apple's thread may be
    // doing right now: asking for a known interface sets it up first, or the process crashes at its start.
    rt::EnsureMultithreaded();
    CLSID known;
    HRESULT hr = CoGetPSClsid(IID_IDispatch, &known);
    if (SUCCEEDED(hr)) {
        hr = getClassObject ? getClassObject(iid, __uuidof(IPSFactoryBuffer), factory.Put()) : E_NOINTERFACE;
    }
    if (SUCCEEDED(hr)) {
        hr = static_cast<IPSFactoryBuffer*>(factory.Get())
                 ->CreateProxy(&owner, iid, reinterpret_cast<IRpcProxyBuffer**>(buffer.Put()), proxy.Put());
    }
    if (FAILED(hr) || !proxy) {
        failure = "Apple's proxies are not reachable (code " + HresultText(hr) + ")";
        return false;
    }
    void** entry = VtableEntry(proxy.Get(), amp::kLibraryExecAgentCommand);
    g_execCommand = reinterpret_cast<ExecCommandFn>(*entry);
    void* original = nullptr;
    return HookVtableEntry(entry, reinterpret_cast<void*>(&ExecCommand), &original, failure);
}

}  // namespace

bool FollowAgentConnection(std::string& failure) {
    static const std::string& trouble = *[] {
        auto* why = new std::string;
        if (!HookProxies(*why) && why->empty()) *why = "Apple's proxies cannot be followed";
        return why;
    }();
    failure = trouble;
    return trouble.empty();
}

std::string SendAgentCommand(const std::string& command, std::string& failure) {
    if (!FollowAgentConnection(failure)) return {};
    rt::EnsureMultithreaded();
    rt::Ref library;
    {
        Connection& connection = TheConnection();
        std::lock_guard guard(connection.lock);
        library = connection.library;
    }
    if (!library) {
        failure = "Apple Music's window has not talked to its engine yet";
        return {};
    }
    const rt::HString text(FromUtf8(command));
    rt::Ref operation;
    const HRESULT hr = g_execCommand.load()(library.Get(), text.Get(), operation.Put());
    if (FAILED(hr) || !operation) {
        failure = "Apple's engine did not take the command (code " + HresultText(hr) + ")";
        return {};
    }
    HSTRING answer = nullptr;
    if (!rt::Wait(operation, kAnswerTimeoutMs) ||
        FAILED(rt::CallSlot(operation, rt::kAsyncGetResultsSlot, &answer))) {
        failure = "Apple's engine did not answer";
        return {};
    }
    return rt::TakeString(answer);
}

}  // namespace ampify::win
