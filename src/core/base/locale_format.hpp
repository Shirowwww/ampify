#pragma once

// Numbers and dates as people write them in a locale, from Windows' own data: the script engine has none.

#include <string>
#include <string_view>

namespace ampify::i18n {

// Between the thousands and before the decimals: "11 974,5" in French, "11,974.5" in English.
struct NumberMarks {
    std::string group;
    std::string decimal;
};
NumberMarks NumberMarksOf(std::string_view locale);

// A day with its short month: "25 déc. 2026" for "fr-FR", "Dec 25, 2026" for "en-US". `month` and `day` start at 1. A
// day that does not exist gives "".
std::string DateText(std::string_view locale, int year, int month, int day);

}  // namespace ampify::i18n
