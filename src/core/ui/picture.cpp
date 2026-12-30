#include "picture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <system_error>
#include <utility>

#include "../base/md5.hpp"
#include "../base/text_util.hpp"
#include "ui_vocab.hpp"

namespace ampify {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kKeptPictures = 12;
constexpr std::string_view kPictureEnd = ".png";
constexpr std::size_t kMd5Length = 32;

// Reads the members of one object, and keeps the first thing wrong with them.
class Reader {
public:
    Reader(const Json& object, std::string where) : m_object(object), m_where(std::move(where)) {}

    double Number(std::string_view name, double low, double high, std::optional<double> missing = std::nullopt) {
        const Json* value = m_object.Find(name);
        if (!value && missing) return *missing;
        const double* number = value ? value->AsNumber() : nullptr;
        if (number && std::isfinite(*number) && *number >= low && *number <= high) return *number;
        Refuse(std::string(name) + " expects a number between " + ShortestNumberText(low) + " and " + ShortestNumberText(high));
        return low;
    }

    uirender::Background Fill(std::string_view name) {
        const std::string* text = TextAt(name);
        const std::optional<uirender::Background> fill = text ? uirender::ParseBackground(*text) : std::nullopt;
        if (fill && !fill->acrylic && !fill->accent) return *fill;
        Refuse(std::string(name) + " expects #RRGGBB, #AARRGGBB or linear-gradient(#top, #bottom)");
        return {};
    }

    const std::string* TextAt(std::string_view name) const {
        const Json* value = m_object.Find(name);
        return value ? value->AsString() : nullptr;
    }

    void Refuse(const std::string& reason) {
        if (m_error.empty()) m_error = m_where + reason;
    }
    const std::string& error() const { return m_error; }

private:
    const Json& m_object;
    std::string m_where;
    std::string m_error;
};

void ReadText(Reader& reader, const std::string& text, PictureItem& item) {
    static constexpr std::array<std::string_view, 3> kAligns = {"left", "center", "right"};
    item.kind = PictureItem::Kind::Text;
    item.text = text;
    if (CodePointCount(text) > uivocab::kMaxText) reader.Refuse("text is too long");
    item.size = reader.Number("size", uivocab::kMinTextSize, kMaxPictureText, 16);
    item.weight = static_cast<int>(reader.Number("weight", 100, 900, 400));
    item.spacing = reader.Number("spacing", -100, 100, 0);
    item.maxLines = static_cast<int>(reader.Number("maxLines", 1, uivocab::kMaxLines, 1));
    if (const std::string* color = reader.TextAt("color")) {
        const std::optional<uirender::Rgba> parsed = uirender::ParseColor(*color);
        if (parsed) item.color = *parsed;
        else reader.Refuse("color expects #RRGGBB or #AARRGGBB");
    }
    if (const std::string* align = reader.TextAt("align")) {
        if (std::find(kAligns.begin(), kAligns.end(), *align) == kAligns.end()) reader.Refuse("align expects left, center or right");
        item.align = *align;
    }
}

PictureItem ReadItem(Reader& reader) {
    PictureItem item;
    const std::string* text = reader.TextAt("text");
    const std::string* image = reader.TextAt("image");
    item.x = reader.Number("x", -kMaxPictureSide, kMaxPictureSide, 0);
    item.y = reader.Number("y", -kMaxPictureSide, kMaxPictureSide, 0);
    item.width = reader.Number("width", 1, 2 * kMaxPictureSide);
    if (text) {
        ReadText(reader, *text, item);
        return item;
    }
    item.height = reader.Number("height", 1, 2 * kMaxPictureSide);
    item.cornerRadius = reader.Number("cornerRadius", 0, kMaxPictureSide, 0);
    if (image) {
        item.kind = PictureItem::Kind::Image;
        item.text = *image;
        return item;
    }
    if (reader.TextAt("box")) item.fill = reader.Fill("box");
    else reader.Refuse("an item has a box, an image or a text");
    return item;
}

}  // namespace

std::optional<Picture> ReadPicture(const Json& description, std::string* error) {
    const auto fail = [error](const std::string& reason) {
        if (error) *error = reason;
        return std::nullopt;
    };
    if (!description.AsObject()) return fail("an object is expected");
    Reader reader(description, "");
    Picture picture;
    picture.width = static_cast<int>(reader.Number("width", kMinPictureSide, kMaxPictureSide));
    picture.height = static_cast<int>(reader.Number("height", kMinPictureSide, kMaxPictureSide));
    picture.background = reader.Fill("background");
    if (!reader.error().empty()) return fail(reader.error());

    const Json* list = description.Find("items");
    const Json::Array* items = list ? list->AsArray() : nullptr;
    if (!items) return fail("items must be a list");
    if (items->size() > kMaxPictureItems) return fail(std::to_string(kMaxPictureItems) + " items at most");
    for (std::size_t i = 0; i < items->size(); i++) {
        const std::string where = "items[" + std::to_string(i) + "]: ";
        if (!(*items)[i].AsObject()) return fail(where + "an object is expected");
        Reader item((*items)[i], where);
        picture.items.push_back(ReadItem(item));
        if (!item.error().empty()) return fail(item.error());
    }
    return picture;
}

bool IsKeptPictureName(std::string_view name) {
    if (name.size() != kMd5Length + kPictureEnd.size() || !name.ends_with(kPictureEnd)) return false;
    return name.substr(0, kMd5Length).find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

std::string KeepPicture(const fs::path& folder, const std::string& png) {
    std::error_code error;
    fs::create_directories(folder, error);
    const std::string name = Md5Hex(png) + std::string(kPictureEnd);
    if (WriteFileAtomically(folder / name, png) != WriteResult::Written) return {};

    std::vector<std::pair<fs::file_time_type, fs::path>> kept;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const std::string other = PathToUtf8(it->path().filename());
        // The new one always stays: once the PC's clock went back, it looks older than the others.
        if (other == name || !IsKeptPictureName(other)) continue;
        const fs::file_time_type written = it->last_write_time(error);
        if (!error) kept.emplace_back(written, it->path());
        error.clear();
    }
    if (kept.size() < kKeptPictures) return name;
    std::sort(kept.begin(), kept.end());
    for (std::size_t i = 0; i <= kept.size() - kKeptPictures; i++) fs::remove(kept[i].second, error);
    return name;
}

}  // namespace ampify
