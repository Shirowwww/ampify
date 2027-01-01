#pragma once

// Apple's public web API (amp-api.music.apple.com), as music.apple.com uses it: the token its web player hands every
// visitor, and the audio analysis of catalog songs (tempo, key, beat and bar grid, loudness, vocal activity, energy,
// valence...). Behind Ampify.music.analysis (src/core/natives/music.cpp). No account, no user token.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../extensions/host.hpp"
#include "../natives/http.hpp"

namespace ampify::appleweb {

inline constexpr std::size_t kMaxIdsPerRequest = 50;  // Apple answers 50 songs at once
inline constexpr std::size_t kMaxIdsPerCall = 250;     // half the cache: the answers and their "us" fallback fit

// The address of the web player's main script in the page of music.apple.com ("/assets/index~abc.js"), or nothing.
std::optional<std::string> IndexScriptPath(std::string_view page);
// The token written in that script: the first JSON web token in quotes ("eyJ...") of three parts, or nothing.
std::optional<std::string> TokenInScript(std::string_view script);

// Catalog ids kept: digits only, at most 20 of them each, duplicates and others dropped, in order, the first
// kMaxIdsPerCall only.
std::vector<std::string> CatalogIds(const std::vector<std::string>& ids);
// A storefront as Apple writes it ("fr"), or "us" for a country where Apple Music has no store.
std::string Storefront(std::string_view storefront);
std::string AnalysisAddress(const std::string& storefront, const std::vector<std::string>& ids);

// {"items":{"<id>":<Apple's attributes>,...}} from one of Apple's answers ({"data":[{"id","attributes"}]}), merged
// into `items` (a JSON object's members, written as text). False when the answer is not that shape.
bool CollectItems(const std::string& answer, std::vector<std::pair<std::string, std::string>>& items);

// The requests the analysis needs, so that tests can stand in for the network.
struct Fetch {
    std::function<HttpResponse(const std::string& url)> get;  // a plain GET
    std::function<HttpResponse(const std::string& url, const HttpHeaders& headers)> getWithHeaders;
};

// The analysis of `ids` (already CatalogIds) in `storefront`, the songs missing there looked for again in "us":
// status 200 and {"items":{...}} (songs Apple has not analysed are left out), or status 0 and the reason. The token is
// kept for the process and fetched again once when Apple refuses it. Any thread; one request at a time.
HttpResponse Analysis(const Fetch& fetch, const std::string& storefront, const std::vector<std::string>& ids);

// One of the catalog's answers: `path` starts with the storefront ("fr/songs/123?include=albums"). Apple's own status
// and text, or status 0 and the reason without a token. The last answers are kept, so the songs of an album asked one
// after the other cost one request. Any thread; one request at a time.
HttpResponse CatalogGet(const Fetch& fetch, const std::string& path);

// The same without keeping the answer, and with others running at the same time: for the many requests of a long list.
HttpResponse CatalogAsk(const Fetch& fetch, const std::string& path);

// Apple refuses searches for a while after some 300 of them in four minutes, to everything on this PC. So sixty may
// go at once, then one every two seconds, and none for half an hour after a refusal. Any thread.
inline constexpr int kTooManyRequests = 429;
// Takes the turn: 0 when the search may go now, else the milliseconds to wait before asking again.
int64_t TakeSearchTurn();
// The milliseconds left of the half hour after a refusal, else 0.
int64_t SearchPauseMs();

// Forgets the kept token, analyses and answers (tests).
void ResetCache();

}  // namespace ampify::appleweb
