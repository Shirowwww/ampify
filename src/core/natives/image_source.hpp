#pragma once

// The pictures an element may show in its interface. Showing one sends a request, whose address can carry what the
// element knows: so it follows the same rule as Ampify.http, the hosts the manifest declares.

#include <functional>
#include <string>
#include <vector>

#include "../base/json.hpp"
#include "../extensions/host.hpp"

namespace ampify {

// Why an element that declares `hosts` may not show the image at `source`, in English, empty when it may: Apple's own
// artworks, an https picture of those hosts, a file of this PC and a cover of the user's library.
std::string ImageRefusal(Host& host, const std::string& source, const std::vector<std::string>& hosts);

// `tree` (checked by ValidateTree) without the image sources `refuses` is true for. The images keep their place, empty.
Json WithoutRefusedImages(Json tree, const std::function<bool(const std::string& source)>& refuses);

// Whether `source` is a picture of a site other than Apple's. The image loader of Windows would follow it to any site it
// redirects to: Ampify downloads it instead (src/win/ui/ui_image_load.*), one NextImageStep at a time.
bool IsRemoteImage(const std::string& source);

// The address of the file at `path`, whose # and % are not the address's own.
std::string FileAddress(const std::string& path);

struct ImageStep {
    std::string address;  // where to ask next, empty when the answer is the last one
    std::string refusal;  // why it may not go on, in English, empty when it may
};

// What follows the answer `status` of `address`, whose Location header is `location`: as for Ampify.http, a redirect is
// followed on the same host only.
ImageStep NextImageStep(const std::string& address, int status, const std::string& location);

}  // namespace ampify
