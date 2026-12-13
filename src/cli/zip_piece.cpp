#include "zip_piece.hpp"

#include <array>
#include <cstdint>
#include <fstream>
#include <system_error>
#include <vector>

#include "archive.hpp"

namespace ampify::cli {

namespace {

constexpr std::uint32_t kLocalSignature = 0x04034b50;
constexpr std::uint32_t kCentralSignature = 0x02014b50;
constexpr std::uint32_t kEndSignature = 0x06054b50;
constexpr std::size_t kLocalSize = 30;
constexpr std::uint16_t kDataDescriptor = 1 << 3;
constexpr std::uint16_t kMadeBy = 20;  // version 2.0, MS-DOS attributes

std::uint32_t Read(const std::array<unsigned char, kLocalSize>& bytes, std::size_t at, int count) {
    std::uint32_t value = 0;
    for (int i = count - 1; i >= 0; i--) value = (value << 8) | bytes[at + i];
    return value;
}

void Put(std::vector<unsigned char>& out, std::uint32_t value, int count) {
    for (int i = 0; i < count; i++) out.push_back(static_cast<unsigned char>(value >> (8 * i)));
}

}  // namespace

std::string CloseZipPiece(const std::filesystem::path& piece, std::string& entry) {
    std::array<unsigned char, kLocalSize> local{};
    std::ifstream in(piece, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(local.data()), local.size()) || Read(local, 0, 4) != kLocalSignature) {
        return "not the start of a zip entry";
    }
    const auto flags = static_cast<std::uint16_t>(Read(local, 6, 2));
    const std::uint32_t packed = Read(local, 18, 4);
    const std::uint32_t nameSize = Read(local, 26, 2);
    const std::uint32_t extraSize = Read(local, 28, 2);
    entry.assign(nameSize, '\0');
    if (!in.read(entry.data(), nameSize)) return "the entry's name is cut short";
    in.close();
    std::string reason;
    if (!IsSafeArchiveEntry(entry, reason)) return entry + ": " + reason;
    if (flags & kDataDescriptor) return entry + ": its sizes are not in its header";
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(piece, ec);
    const std::uint64_t whole = kLocalSize + std::uint64_t{nameSize} + extraSize + packed;
    if (ec || size != whole || size > UINT32_MAX) return entry + ": its sizes do not match the bytes fetched";

    std::vector<unsigned char> tail;
    Put(tail, kCentralSignature, 4);
    Put(tail, kMadeBy, 2);
    tail.insert(tail.end(), local.begin() + 4, local.begin() + 28);  // version needed to name size, as in the header
    Put(tail, 0, 2);  // no extra field
    Put(tail, 0, 2);  // no comment
    Put(tail, 0, 2);  // disk
    Put(tail, 0, 2);  // internal attributes
    Put(tail, 0, 4);  // external attributes
    Put(tail, 0, 4);  // the local header is at the start
    tail.insert(tail.end(), entry.begin(), entry.end());
    const auto directory = static_cast<std::uint32_t>(tail.size());
    Put(tail, kEndSignature, 4);
    Put(tail, 0, 2);  // this disk
    Put(tail, 0, 2);  // the directory's disk
    Put(tail, 1, 2);  // entries on this disk
    Put(tail, 1, 2);  // entries in all
    Put(tail, directory, 4);
    Put(tail, static_cast<std::uint32_t>(size), 4);  // the directory starts where the piece ends
    Put(tail, 0, 2);  // no comment
    std::ofstream out(piece, std::ios::binary | std::ios::app);
    out.write(reinterpret_cast<const char*>(tail.data()), static_cast<std::streamsize>(tail.size()));
    return out ? std::string() : entry + ": cannot complete the piece";
}

}  // namespace ampify::cli
