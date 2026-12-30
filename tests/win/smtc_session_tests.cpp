// Windows only: how Ampify follows Apple Music's session of the Windows media controls, against a fake of the API.
#include <windows.h>

#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include "../../src/win/player/smtc_session.hpp"
#include "../test.hpp"

namespace {

namespace rt = ampify::win::rt;

struct Object {
    void** vtable;
};

struct World {
    int32_t status = 4;
    int64_t position = 100;
    int stateReads = 0;
    int timelineReads = 0;
    bool refuseEvents = false;
    IUnknown* playbackHandler = nullptr;
    IUnknown* timelineHandler = nullptr;
    int64_t seekTo = -1;
    uint32_t sessions = 1;
    Object* session = nullptr;  // the one Windows lists
} g;

template <class F>
void* Fn(F function) {
    void* pointer;
    static_assert(sizeof pointer == sizeof function);
    std::memcpy(&pointer, &function, sizeof pointer);
    return pointer;
}

HRESULT STDMETHODCALLTYPE Refused(Object*) { return E_NOTIMPL; }
// Each fake has one interface, so it answers itself. They live as long as the test program.
HRESULT STDMETHODCALLTYPE Same(Object* self, REFIID, void** out) {
    *out = self;
    return S_OK;
}
ULONG STDMETHODCALLTYPE Counted(Object*) { return 1; }

struct Vtable {
    void* slots[40];
    Vtable() {
        for (void*& slot : slots) slot = Fn(&Refused);
        slots[0] = Fn(&Same);
        slots[1] = slots[2] = Fn(&Counted);
    }
};

Vtable staticsVt, requestVt, managerVt, listVt, sessionVt, infoVt, timelineVt, acceptedVt;
Object statics{staticsVt.slots}, request{requestVt.slots}, manager{managerVt.slots}, list{listVt.slots},
    session{sessionVt.slots}, laterSession{sessionVt.slots}, info{infoVt.slots}, timeline{timelineVt.slots},
    accepted{acceptedVt.slots};

template <Object* target>
HRESULT STDMETHODCALLTYPE Give(Object*, void** out) {
    *out = target;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Completed(Object*, int32_t* status) {
    *status = 1;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Accepted(Object*, unsigned char* out) {
    *out = 1;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE SessionAt(Object*, uint32_t, void** out) {
    *out = g.session;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE SessionCount(Object*, uint32_t* count) {
    *count = g.sessions;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE AppId(Object*, HSTRING* out) {
    constexpr wchar_t kId[] = L"AppleInc.AppleMusicWin_test!App";
    return rt::Api()->WindowsCreateString(kId, static_cast<UINT32>(std::size(kId) - 1), out);
}
HRESULT STDMETHODCALLTYPE PlaybackInfo(Object*, void** out) {
    ++g.stateReads;
    *out = &info;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Timeline(Object*, void** out) {
    ++g.timelineReads;
    *out = &timeline;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Status(Object*, int32_t* out) {
    *out = g.status;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Start(Object*, int64_t* out) {
    *out = 50;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Position(Object*, int64_t* out) {
    *out = g.position;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE Seek(Object*, int64_t ticks, void** out) {
    g.seekTo = ticks;
    *out = &accepted;
    return S_OK;
}
template <IUnknown* World::* handler>
HRESULT STDMETHODCALLTYPE Add(Object*, IUnknown* added, int64_t* token) {
    if (g.refuseEvents) return E_FAIL;
    added->AddRef();
    g.*handler = added;
    *token = 7;
    return S_OK;
}
template <IUnknown* World::* handler>
HRESULT STDMETHODCALLTYPE Remove(Object*, int64_t) {
    if (g.*handler) (g.*handler)->Release();
    g.*handler = nullptr;
    return S_OK;
}

// What Windows does after it replaced the state or the timeline: ITypedEventHandler.Invoke, slot 3.
void Raise(IUnknown* handler) { rt::CallSlot(handler, 3, &session, nullptr); }

HRESULT FakeControls(std::wstring_view name, const GUID&, void** out) {
    *out = name.starts_with(L"Windows.Media.Control.") ? &statics : nullptr;
    return *out ? S_OK : REGDB_E_CLASSNOTREG;
}

struct FakeWindows {
    FakeWindows() {
        g = World{};
        g.session = &session;
        staticsVt.slots[6] = Fn(&Give<&request>);
        requestVt.slots[7] = acceptedVt.slots[7] = Fn(&Completed);
        requestVt.slots[8] = Fn(&Give<&manager>);
        acceptedVt.slots[8] = Fn(&Accepted);
        managerVt.slots[7] = Fn(&Give<&list>);
        listVt.slots[6] = Fn(&SessionAt);
        listVt.slots[7] = Fn(&SessionCount);
        sessionVt.slots[6] = Fn(&AppId);
        sessionVt.slots[8] = Fn(&Timeline);
        sessionVt.slots[9] = Fn(&PlaybackInfo);
        sessionVt.slots[24] = Fn(&Seek);
        sessionVt.slots[25] = Fn(&Add<&World::timelineHandler>);
        sessionVt.slots[26] = Fn(&Remove<&World::timelineHandler>);
        sessionVt.slots[27] = Fn(&Add<&World::playbackHandler>);
        sessionVt.slots[28] = Fn(&Remove<&World::playbackHandler>);
        infoVt.slots[7] = Fn(&Status);
        timelineVt.slots[6] = Fn(&Start);
        timelineVt.slots[7] = timelineVt.slots[11] = Fn(&Position);
        timelineVt.slots[10] = Fn(&Position);
        rt::SetActivationHookForTests(FakeControls);
    }
    ~FakeWindows() { rt::SetActivationHookForTests(nullptr); }
};

}  // namespace

TEST_CASE(SmtcSession_ReadsTheStateOnlyWhenWindowsAnnouncesAChange) {
    FakeWindows windows;
    std::string failure;
    {
        ampify::win::SmtcSession smtc;
        CHECK(smtc.Start(failure));
        std::optional<ampify::SmtcReading> first = smtc.Read();
        CHECK(first && first->status == 4 && first->positionTicks == 100);
        for (int i = 0; i < 20; ++i) smtc.Read();
        CHECK(g.stateReads == 1 && g.timelineReads == 1);  // polling asks Windows nothing more

        g.status = 5;
        g.position = 900;
        Raise(g.playbackHandler);
        std::optional<ampify::SmtcReading> paused = smtc.Read();
        CHECK(paused && paused->status == 5 && paused->positionTicks == 100);
        Raise(g.timelineHandler);
        std::optional<ampify::SmtcReading> moved = smtc.Read();
        CHECK(moved && moved->status == 5 && moved->positionTicks == 900);
        CHECK(g.stateReads == 2 && g.timelineReads == 2);

        CHECK(smtc.Command(ampify::PlayerCommand::Seek, 1));
        CHECK(g.seekTo == 50 + 10'000);  // from the start of the timeline
        CHECK(g.timelineReads == 2);
    }
    CHECK(!g.playbackHandler && !g.timelineHandler);  // both handlers removed
}

// Apple Music closed and opened again, while Ampify runs in the process that stays.
TEST_CASE(SmtcSession_FollowsTheSessionThatComesBackAfterOneThatWent) {
    FakeWindows windows;
    std::string failure;
    ampify::win::SmtcSession smtc(20);
    CHECK(smtc.Start(failure));
    CHECK(smtc.Read() && smtc.Found());
    auto readUntil = [&](auto done) {
        for (int i = 0; i < 500; ++i) {
            if (done(smtc.Read())) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };

    g.sessions = 0;
    CHECK(readUntil([](const auto& reading) { return !reading; }));
    CHECK(!smtc.Found());
    CHECK(!g.playbackHandler && !g.timelineHandler);

    g.sessions = 1;
    g.session = &laterSession;
    g.status = 5;
    CHECK(readUntil([](const auto& reading) { return reading && reading->status == 5; }));

    // Gone and back between two looks: it is another session all the same.
    g.session = &session;
    g.status = 4;
    CHECK(readUntil([](const auto& reading) { return reading && reading->status == 4; }));
}

TEST_CASE(SmtcSession_IsNotFoundWhenWindowsRefusesItsEvents) {
    FakeWindows windows;
    g.refuseEvents = true;
    std::string failure;
    ampify::win::SmtcSession smtc;
    CHECK(smtc.Start(failure));
    CHECK(!smtc.Read());
    CHECK(!smtc.Found());
}
