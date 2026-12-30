#include "catalog_reading.hpp"

#include <cctype>
#include <optional>
#include <utility>

#include "../base/text_util.hpp"

namespace ampify::appleweb {

std::string TextOf(const Json* object, std::string_view name) {
    const Json* value = object ? object->Find(name) : nullptr;
    const std::string* text = value ? value->AsString() : nullptr;
    return text ? *text : std::string();
}

double NumberOf(const Json* object, std::string_view name) {
    const Json* value = object ? object->Find(name) : nullptr;
    const double* number = value ? value->AsNumber() : nullptr;
    return number ? *number : 0;
}

const Json* Path(const Json* object, std::initializer_list<std::string_view> names) {
    for (std::string_view name : names) object = object ? object->Find(name) : nullptr;
    return object;
}

const Json::Array& ListOf(const Json* value) {
    static const Json::Array kNone;
    const Json::Array* items = value ? value->AsArray() : nullptr;
    return items ? *items : kNone;
}

std::string Plain(std::string_view text) {
    constexpr std::string_view kGeneralPunctuation = "\xE2\x80";  // U+2000 to U+203F, three bytes each
    const std::string folded = FoldedText(text);
    std::string plain;
    for (std::size_t i = 0; i < folded.size(); i++) {
        const auto c = static_cast<unsigned char>(folded[i]);
        if (std::string_view(folded).substr(i).starts_with(kGeneralPunctuation)) i += 2;
        else if (c >= 0x80 || std::isalnum(c)) plain += folded[i];
    }
    return plain;
}

std::string Escaped(std::string_view text) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string escaped;
    for (const char character : text) {
        const auto c = static_cast<unsigned char>(character);
        if (c < 0x80 && std::isalnum(c)) escaped += character;
        else escaped += {'%', kHex[c >> 4], kHex[c & 15]};
    }
    return escaped;
}

Json Asked::Get(const std::string& path) {
    constexpr int kHttpOk = 200;
    constexpr int kHttpNotFound = 404;
    if (!m_failure.empty()) return Json();
    const HttpResponse answer = CatalogGet(m_fetch, m_storefront + path);
    if (answer.status == kHttpNotFound) return Json();
    std::optional<Json> json = answer.status == kHttpOk ? Json::Parse(answer.text) : std::nullopt;
    if (json) return *std::move(json);
    m_failure = answer.status == 0 ? answer.text : "Apple's catalog answered " + std::to_string(answer.status);
    return Json();
}

}  // namespace ampify::appleweb
