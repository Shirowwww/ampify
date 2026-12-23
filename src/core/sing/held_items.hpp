#pragma once

// What comes with a Dolby Atmos object besides its sound (its place in the room), held back as long as the sound is:
// Apple writes it again with every block, so only its changes are kept, each with the first frame it is for.
// One thread, and no memory taken after the constructor.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace ampify::sing {

class HeldItems {
public:
    static constexpr size_t kBytes = 240;    // of one object's items in one block
    static constexpr size_t kChanges = 512;  // a change every 10 ms for 5 s, more than any delay

    explicit HeldItems(size_t objects) : m_objects(objects) {}

    void Clear() {
        for (Object& object : m_objects) object.count = 0;
    }

    // `bytes` is what `object` carries from `frame` on. More than kBytes is refused: the object keeps its last.
    void Take(size_t object, std::int64_t frame, std::span<const std::uint8_t> bytes) {
        if (object >= m_objects.size() || bytes.empty() || bytes.size() > kBytes) return;
        Object& to = m_objects[object];
        if (to.count > 0 && std::ranges::equal(Bytes(Newest(to)), bytes)) return;
        Change& change = to.changes[to.count++ % kChanges];
        change.frame = frame;
        change.size = bytes.size();
        std::ranges::copy(bytes, change.bytes.begin());
    }

    // What `object` carried at `frame`; empty when nothing was taken by then.
    std::span<const std::uint8_t> At(size_t object, std::int64_t frame) const {
        if (object >= m_objects.size()) return {};
        const Object& from = m_objects[object];
        const std::uint64_t oldest = from.count > kChanges ? from.count - kChanges : 0;
        for (std::uint64_t i = from.count; i > oldest; i--) {
            const Change& change = from.changes[(i - 1) % kChanges];
            if (change.frame <= frame) return Bytes(change);
        }
        return {};
    }

private:
    struct Change {
        std::int64_t frame = 0;
        size_t size = 0;
        std::array<std::uint8_t, kBytes> bytes{};
    };
    struct Object {
        std::vector<Change> changes = std::vector<Change>(kChanges);
        std::uint64_t count = 0;  // changes since the last Clear
    };

    static const Change& Newest(const Object& object) { return object.changes[(object.count - 1) % kChanges]; }
    static std::span<const std::uint8_t> Bytes(const Change& change) { return {change.bytes.data(), change.size}; }

    std::vector<Object> m_objects;
};

}  // namespace ampify::sing
