#pragma once
// What a backend keeps about the elements of the app, by id. A table registers with its owner where it is declared, so
// a new one is swept and forgotten with the others without being named anywhere else. Portable.
//
// An id is an address: once its element is gone, a new one may take it. Each declaration says when an entry goes, what
// is given back then, and what a new element under an old id does to it.

#include <functional>
#include <map>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

#include "tree.hpp"

namespace ampify::theme {

// The owner. Declared before its tables, which live as long as it does.
class ElementTables {
public:
    class Table;

    // A new element took the id of one that is gone. Last declared first, as destructors run.
    void Forget(NodeId id);
    // Drops the entries of the elements that are gone, in the order of the declarations.
    void Sweep();

private:
    std::vector<Table*> m_tables;
};

// The life of a table whose entries hold no reference to their element: they go when `leader` sweeps that element out,
// if `when` (none: always) says so.
struct GoesWith {
    ElementTables::Table& leader;
    std::function<bool(NodeId)> when = {};
};

class ElementTables::Table {
public:
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;

    virtual void Taken(NodeId id) = 0;   // by a new element
    virtual void DropId(NodeId id) = 0;  // every entry of the element
    virtual void Sweep() = 0;

protected:
    explicit Table(ElementTables& owner) { owner.m_tables.push_back(this); }
    Table(ElementTables& owner, const GoesWith& life) : Table(owner) {
        life.leader.m_followers.push_back({this, life.when});
    }
    ~Table() = default;

    void DropFollowers(NodeId id) const {
        for (const Follower& follower : m_followers) {
            if (!follower.when || follower.when(id)) follower.table->DropId(id);
        }
    }

private:
    struct Follower {
        Table* table;
        std::function<bool(NodeId)> when;
    };
    std::vector<Follower> m_followers;
};

inline void ElementTables::Forget(NodeId id) {
    for (Table* table : std::views::reverse(m_tables)) table->Taken(id);
}

inline void ElementTables::Sweep() {
    for (Table* table : m_tables) table->Sweep();
}

// What a new element under the id of a gone one does to a table.
enum class WhenTaken {
    Drop,   // the entries of the id go
    Sweep,  // the whole table is swept: its entries know their own element
    Keep,   // nothing before the next sweep: whoever reads an entry compares its element
};

template <class Value, class Key>
struct TableRules {
    std::function<void(const Key&, Value&)> release = {};  // gives back what the entry holds, just before it goes
    WhenTaken whenTaken = WhenTaken::Drop;
};

// For a table's `gone`: the weak reference `reference` of the entry is dead, or the entry itself when it is one.
template <class Value, class Reference>
auto WhenDead(Reference Value::*reference) {
    return [reference](const auto&, const Value& value) { return !(value.*reference).get(); };
}
inline auto WhenDead() {
    return [](const auto&, const auto& reference) { return !reference.get(); };
}

// A map by element, or by element and something else (its property). `erase` only takes an entry out; Drop, DropAll
// and the owner run its `release` first. The table's own destructor releases nothing.
template <class Value, class Key = NodeId>
class ElementTable final : public ElementTables::Table, private std::map<Key, Value> {
    using Map = std::map<Key, Value>;

public:
    using Gone = std::function<bool(const Key&, const Value&)>;

    ElementTable(ElementTables& owner, Gone gone, TableRules<Value, Key> rules = {})
        : Table(owner), m_gone(std::move(gone)), m_rules(std::move(rules)) {}
    ElementTable(ElementTables& owner, const GoesWith& life) : Table(owner, life) {}

    using Map::operator[];
    using Map::at;
    using Map::begin;
    using Map::count;
    using Map::emplace;
    using Map::empty;
    using Map::end;
    using Map::erase;
    using Map::find;
    using Map::insert_or_assign;
    using Map::size;
    using Map::try_emplace;

    // True when there was an entry. By key throughout: a release may run the app's own code, which may change the
    // table.
    bool Drop(const Key& key) {
        auto known = Map::find(key);
        if (known == Map::end()) return false;
        if (m_rules.release) m_rules.release(known->first, known->second);
        Map::erase(key);
        return true;
    }
    void DropAll() {
        while (!Map::empty()) Drop(Key(Map::begin()->first));
    }

    void Taken(NodeId id) override {
        if (m_rules.whenTaken == WhenTaken::Drop) DropId(id);
        if (m_rules.whenTaken == WhenTaken::Sweep) Sweep();
    }

    void DropId(NodeId id) override {
        for (auto known = FirstOf(id); known != Map::end() && IdOf(known->first) == id; known = FirstOf(id)) {
            Drop(Key(known->first));
        }
    }

    void Sweep() override {
        if (!m_gone) return;  // GoesWith: its leader sweeps it
        std::vector<Key> gone;
        for (const auto& [key, value] : static_cast<const Map&>(*this)) {
            if (m_gone(key, value)) gone.push_back(key);
        }
        for (const Key& key : gone) {
            DropFollowers(IdOf(key));
            Drop(key);
        }
    }

private:
    static constexpr bool kById = std::is_same_v<Key, NodeId>;

    static NodeId IdOf(const Key& key) {
        if constexpr (kById) {
            return key;
        } else {
            return key.first;
        }
    }
    auto FirstOf(NodeId id) {
        if constexpr (kById) {
            return Map::find(id);
        } else {
            return Map::lower_bound(Key{id, {}});
        }
    }

    Gone m_gone;
    TableRules<Value, Key> m_rules;
};

}  // namespace ampify::theme
