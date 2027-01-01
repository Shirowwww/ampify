#pragma once

// Songs of Apple's catalog by their codes, many in one request, and by a search. Behind Ampify.music.songs and
// Ampify.music.search (src/core/natives/music.cpp), for what matches lists made elsewhere.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "apple_web.hpp"

namespace ampify::appleweb {

enum class SongKey {
    Isrc,  // the code of a recording; several songs may bear it, one per album
    Id,    // of the catalog
    Upc,   // the code of an album: all its songs
};

// "isrc", "ids" or "upc"; nothing for another word.
std::optional<SongKey> SongKeyOf(std::string_view name);
// The most codes Apple answers in one request.
std::size_t MaxCodes(SongKey key);
// Whether `code` has the form of that key.
bool IsCode(SongKey key, std::string_view code);

// Status 200 and {"songs":[{"id","isrc","title","artist","album","durationMs","rating","date","playable","artwork","url",
// "albumArtist","albumDate","compilation","single","upc"}]}, in Apple's order, upc only for SongKey::Upc. Codes Apple does
// not know are missing. Status 0 and the reason when Apple cannot be reached. Any thread.
HttpResponse Songs(const Fetch& fetch, const std::string& storefront, SongKey key, const std::vector<std::string>& codes);

// The same for a search, best first. Status 429 and the milliseconds to wait when Apple is not to be asked yet.
HttpResponse SearchSongs(const Fetch& fetch, const std::string& storefront, const std::string& text);

}  // namespace ampify::appleweb
