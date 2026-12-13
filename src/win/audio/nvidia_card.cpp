#include "nvidia_card.hpp"

#include <windows.h>
#include <dxgi.h>

namespace ampify::win {

namespace {

constexpr UINT kNvidiaVendor = 0x10DE;

bool FindNvidiaCard() {
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return false;
    bool found = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; !found && factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 description{};
        if (SUCCEEDED(adapter->GetDesc1(&description))) {
            found = description.VendorId == kNvidiaVendor && !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE);
        }
        adapter->Release();
    }
    factory->Release();
    return found;
}

}  // namespace

bool HasNvidiaCard() {
    static const bool found = FindNvidiaCard();
    return found;
}

}  // namespace ampify::win
