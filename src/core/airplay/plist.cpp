#include "plist.hpp"

#include <cstring>

#include "../base/text_util.hpp"

namespace ampify::airplay {

namespace {

constexpr std::string_view kMagic = "bplist00";
constexpr size_t kTrailerSize = 32;
constexpr int kMaxDepth = 32;
// Objects read in all, references followed again included: arrays that each hold the next one twice would otherwise
// read 2^32 objects from a few hundred bytes. A device's answers hold a few hundred.
constexpr size_t kMaxObjectsRead = 1 << 16;

void AppendBigEndian(std::string& out, uint64_t value, int size) {
    for (int shift = 8 * (size - 1); shift >= 0; shift -= 8) out.push_back(static_cast<char>((value >> shift) & 0xFF));
}

uint64_t ReadBigEndian(std::string_view data, size_t at, size_t size) {
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i) value = (value << 8) | static_cast<uint8_t>(data[at + i]);
    return value;
}

void AppendInteger(std::string& out, int64_t value) {
    int power = value < 0 ? 3 : value < 0x100 ? 0 : value < 0x10000 ? 1 : value < 0x100000000LL ? 2 : 3;
    out.push_back(static_cast<char>(0x10 | power));
    AppendBigEndian(out, static_cast<uint64_t>(value), 1 << power);
}

void AppendMarker(std::string& out, uint8_t kind, size_t count) {
    if (count < 15) {
        out.push_back(static_cast<char>(kind | count));
        return;
    }
    out.push_back(static_cast<char>(kind | 0x0F));
    AppendInteger(out, static_cast<int64_t>(count));
}

// UTF-8 to UTF-16 code units; a broken sequence becomes U+FFFD.
std::u16string ToUtf16(std::string_view text) {
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        uint8_t lead = static_cast<uint8_t>(text[i]);
        int extra = lead < 0x80 ? 0 : (lead >> 5) == 6 ? 1 : (lead >> 4) == 14 ? 2 : (lead >> 3) == 30 ? 3 : -1;
        uint32_t code = extra == 0 ? lead : extra == 1 ? lead & 0x1F : extra == 2 ? lead & 0x0F : lead & 0x07;
        bool valid = extra >= 0 && i + extra < text.size();
        for (int k = 1; valid && k <= extra; ++k) {
            uint8_t next = static_cast<uint8_t>(text[i + k]);
            valid = (next & 0xC0) == 0x80;
            code = (code << 6) | (next & 0x3F);
        }
        if (!valid) code = 0xFFFD;
        i += valid ? extra + 1 : 1;
        if (code >= 0x10000) {
            code -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 | (code >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 | (code & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(code));
        }
    }
    return out;
}

class Writer {
public:
    explicit Writer(size_t count) : m_refSize(count < 256 ? 1 : 2) {}

    size_t Add(const Plist& value) {
        size_t index = m_objects.size();
        m_objects.emplace_back();
        std::string out;
        switch (value.type) {
            case Plist::Type::Null: out.push_back('\0'); break;
            case Plist::Type::Bool: out.push_back(value.boolean ? '\x09' : '\x08'); break;
            case Plist::Type::Integer: AppendInteger(out, value.integer); break;
            case Plist::Type::Real: AppendReal(out, value.real); break;
            case Plist::Type::String: AppendString(out, value.bytes); break;
            case Plist::Type::Data: AppendMarker(out, 0x40, value.bytes.size()); out += value.bytes; break;
            case Plist::Type::Array: out = Container(value); break;
            case Plist::Type::Dict: out = Container(value); break;
        }
        m_objects[index] = std::move(out);
        return index;
    }

    std::string Finish() const {
        std::string out(kMagic);
        std::vector<uint64_t> offsets;
        for (const std::string& object : m_objects) {
            offsets.push_back(out.size());
            out += object;
        }
        uint64_t tableOffset = out.size();
        int offsetSize = tableOffset < 0x100 ? 1 : tableOffset < 0x10000 ? 2 : 4;
        for (uint64_t offset : offsets) AppendBigEndian(out, offset, offsetSize);
        out.append(6, '\0');
        out.push_back(static_cast<char>(offsetSize));
        out.push_back(static_cast<char>(m_refSize));
        AppendBigEndian(out, m_objects.size(), 8);
        AppendBigEndian(out, 0, 8);
        AppendBigEndian(out, tableOffset, 8);
        return out;
    }

private:
    static void AppendReal(std::string& out, double value) {
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        out.push_back('\x23');
        AppendBigEndian(out, bits, 8);
    }

    static void AppendString(std::string& out, const std::string& text) {
        bool ascii = true;
        for (char c : text) ascii = ascii && static_cast<uint8_t>(c) < 0x80;
        if (ascii) {
            AppendMarker(out, 0x50, text.size());
            out += text;
            return;
        }
        std::u16string units = ToUtf16(text);
        AppendMarker(out, 0x60, units.size());
        for (char16_t unit : units) AppendBigEndian(out, unit, 2);
    }

    std::string Container(const Plist& value) {
        std::vector<size_t> refs;
        if (value.type == Plist::Type::Array) {
            for (const Plist& item : value.items) refs.push_back(Add(item));
        } else {
            for (const auto& entry : value.entries) refs.push_back(Add(Plist::String(entry.first)));
            for (const auto& entry : value.entries) refs.push_back(Add(entry.second));
        }
        std::string out;
        size_t count = value.type == Plist::Type::Array ? value.items.size() : value.entries.size();
        AppendMarker(out, value.type == Plist::Type::Array ? 0xA0 : 0xD0, count);
        for (size_t ref : refs) AppendBigEndian(out, ref, m_refSize);
        return out;
    }

    size_t m_refSize;
    std::vector<std::string> m_objects;
};

size_t CountObjects(const Plist& value) {
    size_t count = 1;
    for (const Plist& item : value.items) count += CountObjects(item);
    for (const auto& entry : value.entries) count += 1 + CountObjects(entry.second);
    return count;
}

struct Reader {
    std::string_view data;
    std::vector<uint64_t> offsets;
    size_t refSize = 1;
    mutable size_t objectsRead = 0;

    bool Has(size_t at, size_t size) const { return at <= data.size() && size <= data.size() - at; }

    // The count of a marker's low nibble, or of the integer object that follows a 0x0F nibble. Never more than the
    // plist's bytes, which every counted unit takes one of at least: the sizes made from it then cannot wrap.
    std::optional<size_t> Count(size_t& at, uint8_t marker) const {
        size_t count = marker & 0x0F;
        if (count != 0x0F) return count;
        if (!Has(at, 1)) return std::nullopt;
        uint8_t intMarker = static_cast<uint8_t>(data[at]);
        size_t size = size_t{1} << (intMarker & 0x0F);
        if ((intMarker & 0xF0) != 0x10 || size > 8 || !Has(at + 1, size)) return std::nullopt;
        const uint64_t read = ReadBigEndian(data, at + 1, size);
        if (read > data.size()) return std::nullopt;
        count = static_cast<size_t>(read);
        at += 1 + size;
        return count;
    }

    std::optional<Plist> Object(uint64_t index, int depth) const;
    std::optional<Plist> Text(size_t at, uint8_t marker) const;
    std::optional<Plist> Container(size_t at, uint8_t marker, int depth) const;
};

std::optional<Plist> Reader::Text(size_t at, uint8_t marker) const {
    std::optional<size_t> count = Count(at, marker);
    if (!count) return std::nullopt;
    uint8_t kind = marker & 0xF0;
    size_t size = kind == 0x60 ? *count * 2 : *count;
    if (!Has(at, size)) return std::nullopt;
    if (kind == 0x40) return Plist::Data(std::string(data.substr(at, size)));
    if (kind == 0x50) return Plist::String(std::string(data.substr(at, size)));
    std::string out;
    for (size_t i = 0; i < *count; ++i) {
        uint32_t unit = static_cast<uint32_t>(ReadBigEndian(data, at + 2 * i, 2));
        if (unit >= 0xD800 && unit < 0xDC00 && i + 1 < *count) {
            uint32_t low = static_cast<uint32_t>(ReadBigEndian(data, at + 2 * (i + 1), 2));
            if (low >= 0xDC00 && low < 0xE000) {
                unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        AppendUtf8(out, unit);
    }
    return Plist::String(std::move(out));
}

std::optional<Plist> Reader::Container(size_t at, uint8_t marker, int depth) const {
    std::optional<size_t> count = Count(at, marker);
    bool dict = (marker & 0xF0) == 0xD0;
    if (!count || !Has(at, *count * refSize * (dict ? 2 : 1))) return std::nullopt;
    auto ref = [&](size_t i) { return ReadBigEndian(data, at + i * refSize, refSize); };
    Plist out;
    out.type = dict ? Plist::Type::Dict : Plist::Type::Array;
    for (size_t i = 0; i < *count; ++i) {
        std::optional<Plist> value = Object(ref(dict ? *count + i : i), depth + 1);
        if (!value) return std::nullopt;
        if (!dict) {
            out.items.push_back(std::move(*value));
            continue;
        }
        std::optional<Plist> key = Object(ref(i), depth + 1);
        if (!key || key->type != Plist::Type::String) return std::nullopt;
        out.entries.emplace_back(std::move(key->bytes), std::move(*value));
    }
    return out;
}

std::optional<Plist> Reader::Object(uint64_t index, int depth) const {
    if (depth > kMaxDepth || ++objectsRead > kMaxObjectsRead || index >= offsets.size() || !Has(offsets[index], 1)) {
        return std::nullopt;
    }
    size_t at = static_cast<size_t>(offsets[index]);
    uint8_t marker = static_cast<uint8_t>(data[at]);
    switch (marker & 0xF0) {
        case 0x00:
            if (marker == 0x08 || marker == 0x09) return Plist::Bool(marker == 0x09);
            return Plist{};
        case 0x10: {
            size_t size = size_t{1} << (marker & 0x0F);
            if (size > 16 || !Has(at + 1, size)) return std::nullopt;
            size_t low = size > 8 ? size - 8 : 0;  // a 16-byte integer: its low 8 bytes
            return Plist::Int(static_cast<int64_t>(ReadBigEndian(data, at + 1 + low, size - low)));
        }
        case 0x20:
        case 0x30: {
            size_t size = (marker & 0xF0) == 0x30 ? 8 : size_t{1} << (marker & 0x0F);
            if ((size != 4 && size != 8) || !Has(at + 1, size)) return std::nullopt;
            uint64_t bits = ReadBigEndian(data, at + 1, size);
            if (size == 8) {
                double value = 0;
                std::memcpy(&value, &bits, sizeof(value));
                return Plist::Real(value);
            }
            uint32_t narrow = static_cast<uint32_t>(bits);
            float value = 0;
            std::memcpy(&value, &narrow, sizeof(value));
            return Plist::Real(value);
        }
        case 0x40:
        case 0x50:
        case 0x60: return Text(at + 1, marker);
        case 0xA0:
        case 0xD0: return Container(at + 1, marker, depth);
        default: return std::nullopt;
    }
}

}  // namespace

Plist Plist::Bool(bool value) { Plist p; p.type = Type::Bool; p.boolean = value; return p; }
Plist Plist::Int(int64_t value) { Plist p; p.type = Type::Integer; p.integer = value; return p; }
Plist Plist::Real(double value) { Plist p; p.type = Type::Real; p.real = value; return p; }
Plist Plist::String(std::string value) { Plist p; p.type = Type::String; p.bytes = std::move(value); return p; }
Plist Plist::Data(std::string value) { Plist p; p.type = Type::Data; p.bytes = std::move(value); return p; }
Plist Plist::Array(std::vector<Plist> items) { Plist p; p.type = Type::Array; p.items = std::move(items); return p; }

Plist Plist::Dict(std::vector<std::pair<std::string, Plist>> entries) {
    Plist p;
    p.type = Type::Dict;
    p.entries = std::move(entries);
    return p;
}

const Plist* Plist::Find(std::string_view key) const {
    for (const auto& entry : entries) {
        if (entry.first == key) return &entry.second;
    }
    return nullptr;
}

std::string EncodePlist(const Plist& root) {
    Writer writer(CountObjects(root));
    writer.Add(root);
    return writer.Finish();
}

std::optional<Plist> DecodePlist(std::string_view data) {
    if (data.size() < kMagic.size() + kTrailerSize || data.substr(0, kMagic.size()) != kMagic) return std::nullopt;
    size_t trailer = data.size() - kTrailerSize;
    size_t offsetSize = static_cast<uint8_t>(data[trailer + 6]);
    Reader reader{data, {}, static_cast<uint8_t>(data[trailer + 7])};
    uint64_t count = ReadBigEndian(data, trailer + 8, 8);
    uint64_t top = ReadBigEndian(data, trailer + 16, 8);
    uint64_t table = ReadBigEndian(data, trailer + 24, 8);
    if (offsetSize == 0 || offsetSize > 8 || reader.refSize == 0 || reader.refSize > 8) return std::nullopt;
    if (count > data.size() || table > trailer || count * offsetSize > trailer - table) return std::nullopt;
    for (uint64_t i = 0; i < count; ++i) {
        reader.offsets.push_back(ReadBigEndian(data, static_cast<size_t>(table + i * offsetSize), offsetSize));
    }
    return reader.Object(top, 0);
}

}  // namespace ampify::airplay
