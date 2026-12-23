#pragma once

// The metadata items Apple's player writes with each Dolby Atmos object, in every pass of its spatial stream: the
// object's place in the room, among others. Sing's studio mode holds the sound back, so it holds these back too, or the
// next song's places would come with the end of this one. Not compiled on Linux.

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "../../core/sing/held_items.hpp"

namespace ampify::win::audio_hooks::detail {

// Whose objects: each has a reader of its own, as the two streams pass on two threads.
enum class ItemsOf : int { Apple = 0, Tail = 1 };

// What reads and writes items of `format`, made once per format when a spatial stream opens. Not on an audio thread.
void PrepareObjectItems(const GUID& format);

// One stream's items. Its audio thread only. `items` has one entry per object, null for one without any in this pass.
class ObjectItems {
public:
    ObjectItems(ItemsOf owner, size_t objects);

    void Read(void* const* items, size_t objects);
    // Each object's gain on the left and on the right, from where it is; the middle while that is not known.
    const float* Sides() const { return m_sides.data(); }
    void Hold(std::int64_t frame);  // what was read is for the sound from `frame` on
    // Writes what came with `frame` in place of what was read, where that differs.
    void Give(void* const* items, size_t objects, std::int64_t frame);
    void Clear() { m_held.Clear(); }

private:
    struct Block {
        std::array<std::uint8_t, sing::HeldItems::kBytes> bytes{};
        size_t size = 0;
    };

    ItemsOf m_owner;
    std::vector<Block> m_now;
    std::vector<float> m_sides;
    sing::HeldItems m_held;
};

}  // namespace ampify::win::audio_hooks::detail
