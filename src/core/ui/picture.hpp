#pragma once

// A picture an element describes and Ampify draws, for something to share: boxes, artworks and texts placed in pixels on
// a background. Behind Ampify.picture (src/core/natives/picture.cpp); drawn on Windows by
// src/win/artwork/picture_painter.*. Portable: the description is checked here, before anything is fetched or drawn.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../base/json.hpp"
#include "../ui_render/style_values.hpp"

namespace ampify {

inline constexpr double kMinPictureSide = 16;
inline constexpr double kMaxPictureSide = 2160;
inline constexpr std::size_t kMaxPictureItems = 64;
inline constexpr double kMaxPictureText = 400;  // the size of a text, in pixels

struct PictureItem {
    enum class Kind { Box, Image, Text };
    Kind kind = Kind::Box;
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;  // of a text: 0 lets it take the lines it needs
    double cornerRadius = 0;
    uirender::Background fill;  // a box's colour or gradient
    std::string text;           // a text, or the address of an image
    double size = 16;
    int weight = 400;
    double spacing = 0;  // pixels added between two letters, below 0 to tighten a large number
    uirender::Rgba color{255, 255, 255, 255};
    std::string align = "left";
    int maxLines = 1;
};

struct Picture {
    int width = 0;
    int height = 0;
    uirender::Background background;
    std::vector<PictureItem> items;  // drawn in order, the last on top
};

// The picture `description` asks for, or nullopt with what is wrong with it.
std::optional<Picture> ReadPicture(const Json& description, std::string* error);

// The optional host service that draws it (src/core/extensions/host.hpp says how a capability works).
struct PictureHost {
    static constexpr std::string_view kCapabilityName = "picture";
    virtual ~PictureHost() = default;

    // The PNG file of `picture`, or nullopt with the reason. `images` are the files of its images, by item; an empty one
    // is left out. Called from a worker thread of the element.
    virtual std::optional<std::string> DrawPicture(const Picture& picture, const std::vector<std::string>& images,
                                                   std::string* error) = 0;
    // The folder the element's pictures are kept in until they are saved. Any thread.
    virtual std::filesystem::path PicturesFolder(const std::string& elementId) = 0;
    // Puts a PNG on the clipboard. JavaScript thread.
    virtual bool CopyPicture(const std::string& png) = 0;
    // Writes a PNG in <kit>\output\<id>\ and shows it in its folder. False with the reason.
    virtual bool SavePicture(const std::string& elementId, const std::string& name, const std::string& png,
                             std::string* error) = 0;
};

// Keeps `png` in `folder` under a name made from its content, and only the last few pictures there. The file's name, or
// "" when it could not be written.
std::string KeepPicture(const std::filesystem::path& folder, const std::string& png);
// Whether `name` is one KeepPicture gives: nothing else of the folder, nor out of it, can be asked for.
bool IsKeptPictureName(std::string_view name);

}  // namespace ampify
