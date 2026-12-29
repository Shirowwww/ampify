#include "catalog_stats.hpp"

#include <cmath>

#include "../core/base/json.hpp"

namespace ampify {

namespace {

constexpr double kMostDownloads = 1e12;  // beyond any real count, and still exact in a double

std::optional<std::int64_t> ReadCount(const Json* value) {
    const double* number = value ? value->AsNumber() : nullptr;
    if (!number || *number < 0 || *number > kMostDownloads || std::floor(*number) != *number) return std::nullopt;
    return static_cast<std::int64_t>(*number);
}

// "2026-12-29", else nothing.
std::string ReadDay(const Json* value) {
    constexpr std::string_view kShape = "0000-00-00";
    const std::string* text = value ? value->AsString() : nullptr;
    if (!text || text->size() != kShape.size()) return {};
    for (size_t at = 0; at < kShape.size(); at++) {
        const char c = (*text)[at];
        if (kShape[at] == '-' ? c != '-' : c < '0' || c > '9') return {};
    }
    const int month = std::stoi(text->substr(5, 2));
    const int day = std::stoi(text->substr(8, 2));
    return month >= 1 && month <= 12 && day >= 1 && day <= 31 ? *text : std::string();
}

}  // namespace

CatalogStats ParseCatalogStats(std::string_view text) {
    CatalogStats stats;
    const std::optional<Json> document = Json::Parse(text);
    if (!document || !document->IsObject()) return stats;
    const Json* format = document->Find("statsFormat");
    const Json* elements = document->Find("elements");
    if (!format || !format->IsNumber() || *format->AsNumber() != 1 || !elements || !elements->IsObject()) return stats;
    for (const auto& [id, item] : *elements->AsObject()) {
        if (!item.IsObject()) continue;
        stats[id] = {ReadCount(item.Find("downloads")), ReadDay(item.Find("added")), ReadDay(item.Find("updated"))};
    }
    return stats;
}

std::string StatsUrlBeside(std::string_view catalogUrl) {
    const std::string_view path = catalogUrl.substr(0, catalogUrl.find_first_of("?#"));
    return std::string(path.substr(0, path.rfind('/') + 1)) + "stats.json";
}

}  // namespace ampify
