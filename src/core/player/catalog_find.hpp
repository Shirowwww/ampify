#pragma once

// An artist, album or song of Apple's catalog, found by its name: its page, its artwork and the artwork's colour. Behind
// Ampify.music.find (src/core/natives/music.cpp), for lists that only know names, such as a history of plays.

#include <string>
#include <string_view>

#include "../base/json.hpp"
#include "apple_web.hpp"

namespace ampify::appleweb {

struct Wanted {
    std::string kind;    // "artist", "album" or "song"
    std::string name;
    std::string artist;  // of an album or a song; empty takes the first of that name
};

// Whether a resource of Apple's is the one wanted: the same name, spelling marks aside, by one of the same artists.
bool IsWanted(const Wanted& wanted, const Json& resource);

// The first artist of "A & B", "A, B" or "A feat. B"; empty for a single one.
std::string FirstCredited(std::string_view artists);

// Status 200 and {"found":{"id","name","artist","url","artwork","color"}}, null when Apple has nothing of that name; the
// artwork's address keeps its {w} and {h}. Status 0 and the reason when Apple cannot be reached. Any thread.
HttpResponse Find(const Fetch& fetch, const std::string& storefront, const Wanted& wanted);

}  // namespace ampify::appleweb
