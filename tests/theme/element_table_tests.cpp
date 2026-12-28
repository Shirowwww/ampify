#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../test.hpp"

#include "../../src/core/theme/element_table.hpp"

using namespace ampify::theme;

namespace {

// As a weak reference to an element of the app: null once the element is gone.
struct Reference {
    std::weak_ptr<int> element;
    std::shared_ptr<int> get() const { return element.lock(); }
};

struct Held {
    Reference element;
    std::string before;
};

using Property = std::pair<NodeId, std::string>;

}  // namespace

TEST_CASE(ElementTable_ANewTableIsSweptWithoutBeingNamed) {
    struct Backend {
        ElementTables tables;
        ElementTable<Reference> touched{tables, WhenDead()};
        ElementTable<int> added{tables, GoesWith{touched}};  // the one declaration a new table needs
    };
    Backend backend;
    auto gone = std::make_shared<int>(1), stays = std::make_shared<int>(2);
    backend.touched[1] = {gone};
    backend.touched[2] = {stays};
    backend.added[1] = 10;
    backend.added[2] = 20;

    backend.tables.Sweep();
    CHECK(backend.added.size() == 2);
    gone.reset();
    backend.tables.Sweep();
    CHECK(backend.touched.size() == 1 && backend.added.size() == 1);
    CHECK(backend.added.count(2) == 1);

    backend.tables.Forget(2);  // a new element at that address
    CHECK(backend.touched.empty() && backend.added.empty());
}

TEST_CASE(ElementTable_AFollowerStaysWhileItsConditionSaysSo) {
    bool listed = true;
    ElementTables tables;
    ElementTable<Reference> touched{tables, WhenDead()};
    ElementTable<int> kept{tables, GoesWith{touched, [&](NodeId) { return !listed; }}};
    touched[1] = {};
    kept[1] = 10;
    tables.Sweep();
    CHECK(touched.empty() && kept.size() == 1);
    touched[1] = {};
    listed = false;
    tables.Sweep();
    CHECK(kept.empty());
}

TEST_CASE(ElementTable_AnEntryGivesBackWhatItHeldOnceAndInOrder) {
    std::vector<std::string> back;
    auto note = [&](const auto&, Held& held) { back.push_back(held.before); };
    ElementTables tables;
    ElementTable<Held> first{tables, WhenDead(&Held::element), {.release = note}};
    ElementTable<Held> second{tables, WhenDead(&Held::element), {.release = note}};
    first[1].before = "first";
    second[1].before = "second";
    tables.Sweep();
    CHECK((back == std::vector<std::string>{"first", "second"}));  // as declared
    tables.Sweep();
    CHECK(back.size() == 2);

    back.clear();
    first[1].before = "first";
    second[1].before = "second";
    tables.Forget(1);
    CHECK((back == std::vector<std::string>{"second", "first"}));

    back.clear();
    first[1].before = "erased";
    first.erase(1);  // taken out by its reader, which gives back itself
    CHECK(back.empty() && !first.Drop(1));
}

TEST_CASE(ElementTable_ATakenIdDropsSweepsOrKeepsAsDeclared) {
    ElementTables tables;
    ElementTable<Held> drops{tables, WhenDead(&Held::element)};
    ElementTable<Held> sweeps{tables, WhenDead(&Held::element), {.whenTaken = WhenTaken::Sweep}};
    ElementTable<Held> keeps{tables, WhenDead(&Held::element), {.whenTaken = WhenTaken::Keep}};
    auto alive = std::make_shared<int>(1);
    for (ElementTable<Held>* table : {&drops, &sweeps, &keeps}) {
        (*table)[1].element = {alive};
        (*table)[2];  // gone
    }
    tables.Forget(1);
    CHECK(drops.count(1) == 0 && drops.count(2) == 1);
    CHECK(sweeps.count(1) == 1 && sweeps.count(2) == 0);
    CHECK(keeps.size() == 2);
    tables.Sweep();
    CHECK(keeps.count(1) == 1 && keeps.count(2) == 0);
}

TEST_CASE(ElementTable_EveryPropertyOfAnElementGoesWithIt) {
    ElementTables tables;
    ElementTable<Held, Property> written{tables, WhenDead(&Held::element)};
    for (NodeId id : {1, 2, 3}) {
        written[{id, "Background"}];
        written[{id, "Width"}];
    }
    tables.Forget(2);
    CHECK(written.size() == 4 && written.count({2, "Width"}) == 0);
    CHECK(written.count({1, "Width"}) == 1 && written.count({3, "Background"}) == 1);
}

TEST_CASE(ElementTable_AReleaseMayChangeTheTable) {
    ElementTables tables;
    ElementTable<Held>* self = nullptr;
    ElementTable<Held> table{
        tables, WhenDead(&Held::element), {.release = [&](NodeId id, Held&) { self->erase(id + 1); }}};
    self = &table;
    for (NodeId id : {1, 2, 3}) table[id];
    tables.Sweep();
    CHECK(table.empty());
    for (NodeId id : {1, 2, 3}) table[id];
    table.DropAll();
    CHECK(table.empty());
}
