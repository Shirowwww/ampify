#include "image_source.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string_view>
#include <utility>

#include "../base/text_util.hpp"
#include "../player/player_queue.hpp"
#include "http.hpp"
#include "library.hpp"

namespace ampify {

namespace {

// Whether `path` has a "..": after the drive, enough of them leave it for another computer. Windows reads the dots and
// slashes written %2e, %2f and %5c too, and drops tabs and line breaks, which no file name has.
bool ClimbsUp(std::string path) {
    if (std::ranges::any_of(path, [](char c) { return static_cast<unsigned char>(c) < 0x20; })) return true;
    path = ToLowerAscii(path);
    for (const auto& [code, character] : {std::pair{"%2e", "."}, {"%2f", "/"}, {"%5c", "/"}, {"\\", "/"}}) {
        for (size_t at = path.find(code); at != std::string::npos; at = path.find(code, at)) {
            path.replace(at, std::string_view(code).size(), character);
        }
    }
    return (path + '/').find("/../") != std::string::npos;
}

// A file on a drive ("C:\..." or "file:///C:/..."), or of Apple Music's package. A path without a drive can name a share
// of another computer, which Windows then signs in to.
bool IsFileOfThisPc(std::string_view source) {
    if (source.starts_with("ms-appx:") || source.starts_with("ms-appdata:")) return true;
    constexpr std::string_view kFile = "file:///";
    if (source.starts_with(kFile)) source.remove_prefix(kFile.size());
    const bool onDrive = source.size() > 2 && std::isalpha(static_cast<unsigned char>(source[0])) && source[1] == ':' &&
                         (source[2] == '/' || source[2] == '\\');
    return onDrive && !ClimbsUp(std::string(source));
}

// Of two `children` keys, ValidateTree checks and the renderer reads only the first: the second may hold
// anything, and is left as it is.
void CollectSources(const Json& node, std::set<std::string>& sources) {
    for (const auto& [key, value] : *node.AsObject()) {
        if (key == "src" && value.AsString()) sources.insert(*value.AsString());
        if (key != "children" || &value != node.Find("children")) continue;
        for (const Json& child : *value.AsArray()) CollectSources(child, sources);
    }
}

Json Without(const Json& node, const std::set<std::string>& refused) {
    Json::Object kept;
    for (const auto& [key, value] : *node.AsObject()) {
        if (key == "children" && &value == node.Find("children")) {
            Json::Array children;
            for (const Json& child : *value.AsArray()) children.push_back(Without(child, refused));
            kept.emplace_back(key, Json(std::move(children)));
        } else if (key != "src" || !value.AsString() || !refused.contains(*value.AsString())) {
            kept.emplace_back(key, value);
        }
    }
    return Json(std::move(kept));
}

}  // namespace

std::string ImageRefusal(Host& host, const std::string& source, const std::vector<std::string>& hosts) {
    if (source.empty() || ParseAppleArtworkSource(source) || IsArtworkAddress(source)) return {};
    if (const std::string asked = HttpsHost(source); !asked.empty()) {
        if (std::ranges::find(hosts, asked) != hosts.end()) return {};
        return "missing permission: network:" + asked + " (declare it in manifest.json)";
    }
    if (IsFileOfThisPc(source) || IsLibraryArtwork(host, source)) return {};
    return "an https address or a file of this PC is expected";
}

bool IsRemoteImage(const std::string& source) { return source.starts_with("https://") && !IsArtworkAddress(source); }

std::string FileAddress(const std::string& path) {
    std::string address = "file:///";
    for (const char c : path) {
        if (c == '%') address += "%25";
        else if (c == '#') address += "%23";
        else address += c == '\\' ? '/' : c;
    }
    return address;
}

ImageStep NextImageStep(const std::string& address, int status, const std::string& location) {
    if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) return {};
    if (std::string next = SameHostRedirect(address, location); !next.empty()) return {std::move(next), {}};
    return {{}, HttpsHost(address) + " redirects it to another site, which is not followed"};
}

Json WithoutRefusedImages(Json tree, const std::function<bool(const std::string& source)>& refuses) {
    std::set<std::string> sources;
    CollectSources(tree, sources);
    std::erase_if(sources, [&](const std::string& source) { return !refuses(source); });
    return sources.empty() ? std::move(tree) : Without(tree, sources);
}

}  // namespace ampify
