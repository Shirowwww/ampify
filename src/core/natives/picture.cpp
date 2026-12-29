// Natives of the module picture (src/core/prelude/picture.cpp). Drawing takes no permission: its images come from Apple's
// image server or from the covers of the user's library, and the file stays in the element's cache folder. Copying takes clipboard.write, saving fs.output.

#include "../ui/picture.hpp"

#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/text_util.hpp"
#include "../kit/output_files.hpp"
#include "http.hpp"
#include "library.hpp"

namespace ampify::natives {

namespace {

constexpr int kHttpOk = 200;

// A cover Ampify.library.artwork gave: a file of the folder Apple Music keeps them in, never one from elsewhere.
bool IsLibraryArtwork(Host& host, const std::string& address) {
    LibraryHost* library = host.Capability<LibraryHost>();
    if (!library || address.empty()) return false;
    return Utf8ToPath(address).parent_path() == library->LibraryFile().parent_path() / "artwork";
}

// The artworks of the last picture: another colour or shape of it draws them again.
class ArtworkShelf {
public:
    // The file at `url`, "" when it could not be fetched. Any thread.
    std::string Get(Host& host, const std::string& url) {
        {
            std::lock_guard<std::mutex> guard(m_mutex);
            if (const auto kept = m_files.find(url); kept != m_files.end()) return kept->second;
        }
        std::string bytes;
        if (IsLibraryArtwork(host, url)) bytes = ReadWholeFile(Utf8ToPath(url)).value_or("");
        else if (HttpResponse got = host.HttpGet(url); got.status == kHttpOk) bytes = std::move(got.text);
        if (bytes.empty()) return {};
        std::lock_guard<std::mutex> guard(m_mutex);
        return m_files.insert_or_assign(url, std::move(bytes)).first->second;
    }
    // Lets go of the artworks `picture` does not show. Any thread.
    void KeepOnly(const Picture& picture) {
        const auto shown = [&](const std::string& url) {
            return std::ranges::any_of(picture.items, [&](const PictureItem& item) { return item.text == url; });
        };
        std::lock_guard<std::mutex> guard(m_mutex);
        std::erase_if(m_files, [&](const auto& file) { return !shown(file.first); });
    }

private:
    std::mutex m_mutex;
    std::map<std::string, std::string> m_files;
};

ArtworkShelf& Shelf() {
    static ArtworkShelf shelf;
    return shelf;
}

// Status 200 and {"folder","name"} of the drawn file, or status 0 and the reason. Worker thread.
HttpResponse Draw(Host& host, PictureHost* painter, const std::string& elementId, const Picture& picture) {
    if (!painter) return {0, "pictures are not drawn by this host"};
    std::vector<std::string> images;
    for (const PictureItem& item : picture.items) {
        images.push_back(item.kind == PictureItem::Kind::Image ? Shelf().Get(host, item.text) : std::string());
    }
    Shelf().KeepOnly(picture);
    std::string error;
    const std::optional<std::string> png = painter->DrawPicture(picture, images, &error);
    if (!png) return {0, error};
    const std::filesystem::path folder = painter->PicturesFolder(elementId);
    const std::string name = KeepPicture(folder, *png);
    if (name.empty()) return {0, "the picture could not be written"};
    return {kHttpOk, Json(Json::Object{{"src", Json(PathToUtf8(folder / name))}, {"name", Json(name)}}).Dump()};
}

struct PictureNatives : ScriptBridge {
    // native.pictureDraw(json): starts the drawing and returns its id; the answer comes back as dispatch.http.
    AMPIFY_NATIVE(Draw) {
        const std::optional<Json> description = Json::Parse(String(ctx, argc, argv, 0).value_or(""));
        std::string error = "an object is expected";
        std::optional<Picture> picture = description ? ReadPicture(*description, &error) : std::nullopt;
        if (!picture) return Throw(ctx, "TypeError", "picture.draw: " + error);
        ScriptExtension* ext = Owner(ctx);
        Host* host = &HostOf(ext);
        for (const PictureItem& item : picture->items) {
            if (item.kind != PictureItem::Kind::Image || IsArtworkAddress(item.text) || IsLibraryArtwork(*host, item.text)) continue;
            return Throw(ctx, "TypeError", "picture.draw: an image is an artwork of Apple Music (https://*.mzstatic.com) or "
                                           "one Ampify.library.artwork gave");
        }
        PictureHost* painter = host->Capability<PictureHost>();
        const uint32_t id = SubmitHttp(ext, [host, painter, element = ext->id(), picture = *std::move(picture)] {
            return natives::Draw(*host, painter, element, picture);
        });
        return RequestStarted(ctx, id);
    }

    // The bytes of a picture this element drew, "" when `name` is not one or it has gone.
    static std::string Kept(ScriptExtension* ext, PictureHost* painter, const std::string& name) {
        if (!painter || !IsKeptPictureName(name)) return {};
        return ReadWholeFile(painter->PicturesFolder(ext->id()) / name).value_or("");
    }

    // native.pictureCopy(name): true once the picture is on the clipboard.
    AMPIFY_NATIVE(Copy) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "clipboard.write", &failure)) return failure;
        PictureHost* painter = HostOf(ext).Capability<PictureHost>();
        const std::string png = Kept(ext, painter, String(ctx, argc, argv, 0).value_or(""));
        return JS_NewBool(ctx, !png.empty() && painter->CopyPicture(png));
    }

    // native.pictureSave(name, fileName): true once the picture is in the element's output folder, shown there.
    AMPIFY_NATIVE(Save) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "fs.output", &failure)) return failure;
        const std::string file = String(ctx, argc, argv, 1).value_or("");
        if (!IsValidPictureName(file)) {
            return Throw(ctx, "TypeError", "picture.save: name refused '" + file + "' (letters, digits, . _ -, and .png)");
        }
        PictureHost* painter = HostOf(ext).Capability<PictureHost>();
        const std::string png = Kept(ext, painter, String(ctx, argc, argv, 0).value_or(""));
        if (png.empty()) return JS_FALSE;
        std::string error;
        if (painter->SavePicture(ext->id(), file, png, &error)) return JS_TRUE;
        JournalOf(ext).Write("[" + ext->id() + "] picture " + file + " not written: " + error);
        return JS_FALSE;
    }
};

}  // namespace

void DefinePicture(api::NativeScope& scope) {
    scope.Function("pictureDraw", PictureNatives::Draw, 1);
    scope.Function("pictureCopy", PictureNatives::Copy, 1);
    scope.Function("pictureSave", PictureNatives::Save, 2);
}

}  // namespace ampify::natives
