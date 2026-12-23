#pragma once

// The same song in Apple's other version, explicit or clean: on the same album in that version first, else by its title
// and artist. Behind Ampify.music.twin (src/core/natives/music.cpp).

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../base/json.hpp"
#include "apple_web.hpp"

namespace ampify::appleweb {

struct CatalogSong {
    std::string id;
    std::string title;
    std::string artist;
    std::string album;
    std::string rating;  // "explicit", "clean" or ""
    double durationMs = 0;
};

// One resource of Apple's API as a song; nothing for a music video or an entry without attributes.
std::optional<CatalogSong> ReadCatalogSong(const Json& resource);

// The same title, spelling marks aside, about as long, in the version `rating`.
bool IsTwin(const CatalogSong& song, const CatalogSong& candidate, std::string_view rating);

// Of an album's other versions, those in `rating`: the ones named alike with as many songs first.
std::vector<std::string> TwinAlbums(const Json& album, std::string_view rating);

// Status 200 and {"twin":{"id","title","artist","album","rating"}}, the twin null when there is none or when the song
// is not in the version opposite to `rating`; status 0 and the reason when Apple cannot be reached. Any thread.
HttpResponse Twin(const Fetch& fetch, const std::string& storefront, const std::string& id, const std::string& rating);

}  // namespace ampify::appleweb
