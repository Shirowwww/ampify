#include "report_win.hpp"

#include <windows.h>
#include <winevt.h>

#include <array>
#include <cstdio>
#include <iterator>
#include <map>
#include <memory>
#include <type_traits>
#include <vector>

#include "../core/base/text_util.hpp"
#include "../win/system/win_common.hpp"

namespace ampify::cli {

namespace {

constexpr wchar_t kVersionKey[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
constexpr int kFirstWindows11Build = 22000;  // its ProductName still says Windows 10
constexpr size_t kMaxCrashes = 30;

std::string RegistryText(const wchar_t* name) {
    wchar_t text[256] = {};
    DWORD size = sizeof text;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, kVersionKey, name, RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS) return {};
    return win::ToUtf8(text);
}

DWORD RegistryNumber(HKEY root, const wchar_t* key, const wchar_t* name) {
    DWORD number = 0;
    DWORD size = sizeof number;
    return RegGetValueW(root, key, name, RRF_RT_REG_DWORD, nullptr, &number, &size) == ERROR_SUCCESS ? number : 0;
}

// Each screen with the card that drives it, then the cards that drive none.
std::string DisplayLines() {
    std::string lines;
    std::map<std::string, bool> cards;  // whether each one drives a screen
    DISPLAY_DEVICEW display{};
    display.cb = sizeof display;
    for (DWORD index = 0; EnumDisplayDevicesW(nullptr, index, &display, 0); index++) {
        const std::string card = win::ToUtf8(display.DeviceString);
        bool& used = cards[card];
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        if (!(display.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            !EnumDisplaySettingsW(display.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
            continue;
        }
        used = true;
        lines += "Display: " + std::to_string(mode.dmPelsWidth) + " x " + std::to_string(mode.dmPelsHeight) + ", " + card + "\n";
    }
    for (const auto& [card, used] : cards) {
        if (!used) lines += "Display: none, " + card + "\n";
    }
    return lines;
}

struct EventCloser {
    void operator()(void* handle) const { EvtClose(handle); }
};
using EventHandle = std::unique_ptr<std::remove_pointer_t<EVT_HANDLE>, EventCloser>;

struct EventFacts {
    std::wstring provider;
    std::string time;  // local, 2026-12-27 08:00:00
};

EventFacts FactsOf(EVT_HANDLE context, EVT_HANDLE event) {
    DWORD size = 0;
    DWORD count = 0;
    EvtRender(context, event, EvtRenderEventValues, 0, nullptr, &size, &count);  // asks for the size only
    std::vector<EVT_VARIANT> values(size / sizeof(EVT_VARIANT) + 1);  // the texts follow the values in the same block
    size = static_cast<DWORD>(values.size() * sizeof(EVT_VARIANT));
    if (!EvtRender(context, event, EvtRenderEventValues, size, values.data(), &size, &count)) return {};
    EventFacts facts;
    if (values[EvtSystemProviderName].Type == EvtVarTypeString) facts.provider = values[EvtSystemProviderName].StringVal;
    ULARGE_INTEGER created{};
    created.QuadPart = values[EvtSystemTimeCreated].FileTimeVal;
    const FILETIME file{created.LowPart, created.HighPart};
    SYSTEMTIME utc{};
    SYSTEMTIME local{};
    if (FileTimeToSystemTime(&file, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) {
        char text[32];
        std::snprintf(text, sizeof text, "%04u-%02u-%02u %02u:%02u:%02u", local.wYear, local.wMonth, local.wDay,
                      local.wHour, local.wMinute, local.wSecond);
        facts.time = text;
    }
    return facts;
}

// The event's text in the language of Windows, as the Event Viewer shows it.
std::string MessageOf(EVT_HANDLE publisher, EVT_HANDLE event) {
    DWORD size = 0;
    EvtFormatMessage(publisher, event, 0, 0, nullptr, EvtFormatMessageEvent, 0, nullptr, &size);
    std::wstring text(size, L'\0');
    if (size == 0 || !EvtFormatMessage(publisher, event, 0, 0, nullptr, EvtFormatMessageEvent, size, text.data(), &size)) {
        return {};
    }
    std::string message = win::ToUtf8(text.c_str());
    std::erase(message, '\r');
    return message;
}

bool NamesAppleMusicOrAmpify(const std::string& message) {
    const std::string lowered = ToLowerAscii(message);
    for (std::string_view name : {"applemusic", "amplibraryagent", "ampify"}) {
        if (lowered.find(name) != std::string::npos) return true;
    }
    return false;
}

}  // namespace

std::string WindowsText() {
    std::string name = RegistryText(L"ProductName");
    const std::string build = RegistryText(L"CurrentBuild");
    constexpr std::string_view kWindows10 = "Windows 10";
    const size_t at = name.find(kWindows10);
    if (at != std::string::npos && std::atoi(build.c_str()) >= kFirstWindows11Build) name.replace(at, kWindows10.size(), "Windows 11");
    std::string text = "Windows: " + name + " " + RegistryText(L"DisplayVersion") + ", build " + build + "." +
                       std::to_string(RegistryNumber(HKEY_LOCAL_MACHINE, kVersionKey, L"UBR")) + "\n";

    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
    GetUserDefaultLocaleName(locale, static_cast<int>(std::size(locale)));
    text += "Language: " + win::ToUtf8(locale) + ", interface " + win::UserLocaleName() + "\n" + DisplayLines();
    const DWORD dpi = RegistryNumber(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", L"AppliedDPI");
    if (dpi > 0) text += "Scale: " + std::to_string((dpi * 100 + 48) / 96) + "%\n";
    return text;
}

std::string CrashesText() {
    constexpr wchar_t kQuery[] =
        L"*[System[Provider[@Name='Application Error' or @Name='Application Hang'] and "
        L"TimeCreated[timediff(@SystemTime) <= 1209600000]]]";  // 14 days in milliseconds
    const EventHandle found(EvtQuery(nullptr, L"Application", kQuery, EvtQueryChannelPath | EvtQueryReverseDirection));
    const EventHandle context(EvtCreateRenderContext(0, nullptr, EvtRenderContextSystem));
    if (!found || !context) return "Windows' event log could not be read.\n";

    std::string text;
    size_t crashes = 0;
    std::map<std::wstring, EventHandle> publishers;
    std::array<EVT_HANDLE, 16> batch{};
    DWORD count = 0;
    while (crashes < kMaxCrashes && EvtNext(found.get(), static_cast<DWORD>(batch.size()), batch.data(), INFINITE, 0, &count)) {
        for (DWORD i = 0; i < count; i++) {
            const EventHandle event(batch[i]);
            if (crashes == kMaxCrashes) continue;
            const EventFacts facts = FactsOf(context.get(), event.get());
            auto [publisher, isNew] = publishers.try_emplace(facts.provider);
            if (isNew) publisher->second.reset(EvtOpenPublisherMetadata(nullptr, facts.provider.c_str(), nullptr, 0, 0));
            const std::string message = MessageOf(publisher->second.get(), event.get());
            if (!NamesAppleMusicOrAmpify(message)) continue;
            text += "== " + facts.time + " " + win::ToUtf8(facts.provider) + "\n" + message + "\n\n";
            crashes++;
        }
    }
    return text.empty() ? "No crash of Apple Music or Ampify in the last 14 days.\n" : text;
}

}  // namespace ampify::cli
