#include "locale_format.hpp"

#include <cstdio>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <iterator>
#endif

namespace ampify::i18n {

#ifdef _WIN32

namespace {

// A locale name is ASCII letters, digits and hyphens.
std::wstring WideName(std::string_view locale) {
    return std::wstring(locale.begin(), locale.end());
}

std::string Narrow(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    std::string out(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}

std::wstring Info(const std::wstring& locale, LCTYPE type) {
    wchar_t value[128] = {};
    if (GetLocaleInfoEx(locale.c_str(), type | LOCALE_NOUSEROVERRIDE, value, static_cast<int>(std::size(value))) <= 0) return {};
    return value;
}

// The locale's long date ("dddd d MMMM yyyy") without the name of the day and with the short month.
std::wstring ShortMonthPicture(std::wstring picture) {
    constexpr std::wstring_view kWeekday = L"dddd", kLongMonth = L"MMMM", kEdge = L" ,";
    if (std::size_t at = picture.find(kWeekday); at != std::wstring::npos) picture.erase(at, kWeekday.size());
    if (std::size_t at = picture.find(kLongMonth); at != std::wstring::npos) picture.erase(at, 1);
    const std::size_t first = picture.find_first_not_of(kEdge);
    if (first == std::wstring::npos) return {};
    return picture.substr(first, picture.find_last_not_of(kEdge) - first + 1);
}

}  // namespace

NumberMarks NumberMarksOf(std::string_view locale) {
    const std::wstring name = WideName(locale);
    NumberMarks marks{Narrow(Info(name, LOCALE_STHOUSAND)), Narrow(Info(name, LOCALE_SDECIMAL))};
    if (marks.decimal.empty()) return {",", "."};
    return marks;
}

std::string DateText(std::string_view locale, int year, int month, int day) {
    const std::wstring name = WideName(locale);
    const std::wstring picture = ShortMonthPicture(Info(name, LOCALE_SLONGDATE));
    SYSTEMTIME date{};
    date.wYear = static_cast<WORD>(year);
    date.wMonth = static_cast<WORD>(month);
    date.wDay = static_cast<WORD>(day);
    wchar_t text[128] = {};
    if (picture.empty() || GetDateFormatEx(name.c_str(), 0, &date, picture.c_str(), text, static_cast<int>(std::size(text)), nullptr) <= 0) return {};
    return Narrow(text);
}

std::string TimeText(std::string_view locale, int hour, int minute) {
    const std::wstring name = WideName(locale);
    SYSTEMTIME time{};
    time.wHour = static_cast<WORD>(hour);
    time.wMinute = static_cast<WORD>(minute);
    wchar_t text[64] = {};
    const wchar_t* asked = name.empty() ? LOCALE_NAME_USER_DEFAULT : name.c_str();
    if (GetTimeFormatEx(asked, TIME_NOSECONDS, &time, nullptr, text, static_cast<int>(std::size(text))) <= 0) return {};
    return Narrow(text);
}

#else

NumberMarks NumberMarksOf(std::string_view) {
    return {",", "."};
}

std::string DateText(std::string_view, int year, int month, int day) {
    char text[32];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d", year, month, day);
    return text;
}

std::string TimeText(std::string_view, int hour, int minute) {
    char text[16];
    std::snprintf(text, sizeof text, "%02d:%02d", hour, minute);
    return text;
}

#endif

}  // namespace ampify::i18n
