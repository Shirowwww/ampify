#pragma once

// Reading the answers of Apple's catalog (apple_web.hpp): members of its JSON that may be missing, names compared as
// Apple writes them, and one conversation of several requests. Behind song_twin.cpp and catalog_find.cpp.

#include <initializer_list>
#include <string>
#include <string_view>

#include "../base/json.hpp"
#include "apple_web.hpp"

namespace ampify::appleweb {

// A member's text or number, "" or 0 when it is missing or of another type.
std::string TextOf(const Json* object, std::string_view name);
double NumberOf(const Json* object, std::string_view name);

// object.a.b.c, null as soon as one is missing.
const Json* Path(const Json* object, std::initializer_list<std::string_view> names);

// The items of a list, none for anything else.
const Json::Array& ListOf(const Json* value);

// Letters and digits only, as FoldedText gives them: Apple writes "Don't" with either apostrophe, "HUMBLE." with or
// without its stop, and a file of the library may say "Beyonce" or "BEYONCÉ".
std::string Plain(std::string_view text);

// A search term in an address.
std::string Escaped(std::string_view text);

// One conversation with Apple: the first failure ends it.
class Asked {
public:
    Asked(const Fetch& fetch, const std::string& storefront) : m_fetch(fetch), m_storefront(storefront) {}

    // Null when Apple knows no such thing, and after a failure.
    Json Get(const std::string& path);
    const std::string& failure() const { return m_failure; }

private:
    const Fetch& m_fetch;
    const std::string& m_storefront;
    std::string m_failure;
};

}  // namespace ampify::appleweb
