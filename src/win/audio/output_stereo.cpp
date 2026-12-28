#include <windows.h>
#undef GetCurrentTime
#include <initguid.h>  // PKEY_Device_FriendlyName defined here: no library to link for it
#include <mmdeviceapi.h>

#include <functiondiscoverykeys_devpkey.h>  // after mmdeviceapi.h, whose PROPERTYKEY it uses
#include <winrt/base.h>

#include <chrono>
#include <mutex>
#include <utility>

#include "../../core/audio/stereo_outputs.hpp"
#include "../system/win_common.hpp"
#include "hooks_detail.hpp"
#include "output_stereo.hpp"

namespace ampify::win::audio_hooks {

namespace {

constexpr auto kOutputLookEvery = std::chrono::seconds(1);

std::mutex g_outputsLock;
std::set<std::string> g_stereoOutputs;

winrt::com_ptr<IMMDeviceEnumerator> Devices() {
    winrt::com_ptr<IMMDeviceEnumerator> devices;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.put()));
    return devices;
}

std::string KeyOf(IMMDevice* device) {
    LPWSTR id = nullptr;
    if (!device || FAILED(device->GetId(&id)) || !id) return {};
    std::string key = audio::OutputKey(ToUtf8(id));
    CoTaskMemFree(id);
    return key;
}

std::string NameOf(IMMDevice* device) {
    winrt::com_ptr<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, store.put()))) return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    std::string name;
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR) name = ToUtf8(value.pwszVal);
    PropVariantClear(&value);
    return name;
}

}  // namespace

std::vector<AudioOutput> AudioOutputs() {
    std::vector<AudioOutput> outputs;
    winrt::com_ptr<IMMDeviceEnumerator> devices = Devices();
    winrt::com_ptr<IMMDeviceCollection> active;
    UINT count = 0;
    if (!devices || FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, active.put())) ||
        FAILED(active->GetCount(&count))) {
        return outputs;
    }
    for (UINT i = 0; i < count; i++) {
        winrt::com_ptr<IMMDevice> device;
        if (FAILED(active->Item(i, device.put()))) continue;
        AudioOutput output{KeyOf(device.get()), NameOf(device.get())};
        if (!output.key.empty() && !output.name.empty()) outputs.push_back(std::move(output));
    }
    return outputs;
}

void SetStereoOutputs(std::set<std::string> outputs) {
    std::lock_guard lock(g_outputsLock);
    g_stereoOutputs = std::move(outputs);
}

bool FollowOutput() {
    static std::chrono::steady_clock::time_point lookedAt{};
    static bool wanted = false;
    const auto now = std::chrono::steady_clock::now();
    if (now - lookedAt < kOutputLookEvery) return wanted;
    lookedAt = now;
    std::set<std::string> stereo;
    {
        std::lock_guard lock(g_outputsLock);
        stereo = g_stereoOutputs;
    }
    if (stereo.empty()) {
        wanted = false;
    } else {
        // COM stays open on this thread, which lives as long as the process.
        static const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        static winrt::com_ptr<IMMDeviceEnumerator> devices;
        if (!devices && (SUCCEEDED(com) || com == RPC_E_CHANGED_MODE)) devices = Devices();
        winrt::com_ptr<IMMDevice> device;
        // No output just now (one going to sleep, another being plugged in): the last answer holds.
        if (devices && SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, device.put()))) {
            wanted = stereo.contains(KeyOf(device.get()));
        }
    }
    detail::OutputWantsStereo(wanted);
    return wanted;
}

}  // namespace ampify::win::audio_hooks
