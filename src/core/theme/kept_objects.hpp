#pragma once
// The app's own objects that a theme::Value stands for (ValueKind::Opaque): brushes, transforms, templates. The values
// hold them, and the last value of one lets it go: a list would keep those of every page opened. Portable.

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>

#include "tree.hpp"
#include "value_codec.hpp"

namespace ampify::theme {

template <class Object>
class KeptObjects {
public:
    // The value of the object at `identity`, its address: the same as long as one of its values is left.
    Value Keep(const void* identity, Object object) {
        Entry& entry = m_entries[identity];
        std::shared_ptr<const Object> held = entry.object.lock();
        if (!held) {  // never seen, or the address of an object that is gone
            held = std::make_shared<const Object>(std::move(object));
            entry = {m_nextHandle++, held};
        }
        Value value{ValueKind::Opaque, EncodeHandle(entry.handle), held};
        if (m_entries.size() > m_dropAt) {
            std::erase_if(m_entries, [](const auto& known) { return known.second.object.expired(); });
            m_dropAt = kDropAtLeast + 2 * m_entries.size();
        }
        return value;
    }

    // The object of a value of Keep; none for any other value.
    static Object Find(const Value& value) {
        return value.object ? *static_cast<const Object*>(value.object.get()) : Object{nullptr};
    }

    size_t size() const { return m_entries.size(); }

private:
    struct Entry {
        std::uint64_t handle = 0;
        std::weak_ptr<const Object> object;
    };
    static constexpr size_t kDropAtLeast = 64;

    std::unordered_map<const void*, Entry> m_entries;
    std::uint64_t m_nextHandle = 1;
    size_t m_dropAt = kDropAtLeast;
};

}  // namespace ampify::theme
