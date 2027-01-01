#include <windows.h>
#undef GetCurrentTime
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <winrt/base.h>

#include "app_mute.hpp"

#include <cwchar>
#include <iterator>
#include <optional>
#include <string>

namespace ampify::win {

namespace {

bool IsProgram(DWORD process, std::wstring_view program) {
    const winrt::handle handle{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process)};
    wchar_t path[MAX_PATH * 2] = {};
    DWORD length = static_cast<DWORD>(std::size(path));
    if (!handle || !QueryFullProcessImageNameW(handle.get(), 0, path, &length)) return false;
    const std::wstring_view whole(path, length);
    const std::wstring name(whole.substr(whole.find_last_of(L'\\') + 1));
    return _wcsicmp(name.c_str(), std::wstring(program).c_str()) == 0;
}

void VisitOutput(IMMDevice* output, std::wstring_view program, std::optional<bool> muted, AppSounds& sounds) {
    winrt::com_ptr<IAudioSessionManager2> manager;
    winrt::com_ptr<IAudioSessionEnumerator> sessions;
    int count = 0;
    if (FAILED(output->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void())) ||
        FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&count))) {
        return;
    }
    for (int at = 0; at < count; at++) {
        winrt::com_ptr<IAudioSessionControl> control;
        if (FAILED(sessions->GetSession(at, control.put()))) continue;
        const auto session = control.try_as<IAudioSessionControl2>();
        const auto volume = control.try_as<ISimpleAudioVolume>();
        DWORD process = 0;
        BOOL silent = FALSE;
        if (!session || !volume || FAILED(session->GetProcessId(&process)) || !IsProgram(process, program)) continue;
        if (FAILED(volume->GetMute(&silent))) continue;
        sounds.count++;
        if (silent) sounds.muted++;
        if (muted && *muted != (silent != FALSE)) volume->SetMute(*muted ? TRUE : FALSE, nullptr);
    }
}

AppSounds Visit(std::wstring_view program, std::optional<bool> muted) {
    AppSounds sounds;
    winrt::com_ptr<IMMDeviceEnumerator> devices;
    winrt::com_ptr<IMMDeviceCollection> outputs;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.put()))) ||
        FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, outputs.put())) ||
        FAILED(outputs->GetCount(&count))) {
        return sounds;
    }
    for (UINT at = 0; at < count; at++) {
        winrt::com_ptr<IMMDevice> output;
        if (SUCCEEDED(outputs->Item(at, output.put()))) VisitOutput(output.get(), program, muted, sounds);
    }
    return sounds;
}

}  // namespace

AppSounds ReadAppSounds(std::wstring_view program) { return Visit(program, std::nullopt); }

AppSounds SetAppMuted(std::wstring_view program, bool muted) { return Visit(program, muted); }

}  // namespace ampify::win
