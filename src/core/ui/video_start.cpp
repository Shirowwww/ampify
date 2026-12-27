#include "video_start.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>

namespace ampify {

namespace {

using Bytes = std::span<std::uint8_t>;

constexpr std::uint32_t Kind(const char (&name)[5]) {
    std::uint32_t kind = 0;
    for (int i = 0; i < 4; i++) kind = kind << 8 | static_cast<unsigned char>(name[i]);
    return kind;
}

std::uint64_t Read(Bytes from, std::size_t size) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; i++) value = value << 8 | from[i];
    return value;
}

void Write(Bytes to, std::size_t size, std::uint64_t value) {
    for (std::size_t i = size; i > 0; i--, value >>= 8) to[i - 1] = static_cast<std::uint8_t>(value & 0xFF);
}

// Hands `visit` the kind and the content of each box in `boxes`, until one does not fit.
template <typename Visit>
void ForEachBox(Bytes boxes, Visit&& visit) {
    while (boxes.size() >= 8) {
        std::uint64_t size = Read(boxes, 4);
        std::size_t header = 8;
        if (size == 1) {
            if (boxes.size() < 16) return;
            size = Read(boxes.subspan(8), 8);
            header = 16;
        } else if (size == 0) {
            size = boxes.size();  // the last box, to the end
        }
        if (size < header || size > boxes.size()) return;
        visit(static_cast<std::uint32_t>(Read(boxes.subspan(4), 4)),
              boxes.subspan(header, static_cast<std::size_t>(size) - header));
        boxes = boxes.subspan(static_cast<std::size_t>(size));
    }
}

}  // namespace

bool StartVideoAtZero(std::span<std::uint8_t> file) {
    std::map<std::uint32_t, std::uint64_t> starts;  // of each track, by its number
    bool moved = false;
    auto shift = [&](Bytes fragment) {
        std::optional<std::uint32_t> track;
        ForEachBox(fragment, [&](std::uint32_t kind, Bytes box) {
            if (kind == Kind("tfhd") && box.size() >= 8) track = static_cast<std::uint32_t>(Read(box.subspan(4), 4));
            if (kind != Kind("tfdt") || !track || box.empty()) return;
            const std::size_t size = box[0] == 1 ? 8 : 4;  // its version says how wide the time is
            if (box.size() < 4 + size) return;
            const Bytes at = box.subspan(4);
            const std::uint64_t time = Read(at, size);
            const std::uint64_t start = std::min(time, starts.try_emplace(*track, time).first->second);
            if (start == 0) return;
            Write(at, size, time - start);
            moved = true;
        });
    };
    ForEachBox(file, [&](std::uint32_t kind, Bytes box) {
        if (kind != Kind("moof")) return;
        ForEachBox(box, [&](std::uint32_t inner, Bytes fragment) {
            if (inner == Kind("traf")) shift(fragment);
        });
    });
    return moved;
}

}  // namespace ampify
