#pragma once

// Binary property lists (bplist00), the bodies of AirPlay's RTSP SETUP and of the data channel's frames. Only the
// types those carry: null, booleans, integers, reals, strings, data, arrays and dictionaries.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ampify::airplay {

struct Plist {
    enum class Type { Null, Bool, Integer, Real, String, Data, Array, Dict };

    Type type = Type::Null;
    bool boolean = false;
    int64_t integer = 0;
    double real = 0;
    std::string bytes;  // UTF-8 for a string, raw for data
    std::vector<Plist> items;
    std::vector<std::pair<std::string, Plist>> entries;

    static Plist Bool(bool value);
    static Plist Int(int64_t value);
    static Plist Real(double value);
    static Plist String(std::string value);
    static Plist Data(std::string value);
    static Plist Array(std::vector<Plist> items);
    static Plist Dict(std::vector<std::pair<std::string, Plist>> entries);

    // The value of `key` in a dictionary, or null.
    const Plist* Find(std::string_view key) const;
};

std::string EncodePlist(const Plist& root);
// Nothing for bytes that are not a well-formed bplist00, or nest deeper than 32 levels.
std::optional<Plist> DecodePlist(std::string_view data);

}  // namespace ampify::airplay
