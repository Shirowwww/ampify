#pragma once

// The optional host service behind Ampify.color.fromArtwork: an image turned into pixels. See src/core/extensions/host.hpp for how a
// capability works. The Windows host decodes with WIC (src/win/artwork/wic_image.*); without it, fromArtwork rejects with the
// reason.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

struct RgbaImage {
    std::vector<uint8_t> pixels;  // RGBA, row by row
    uint32_t width = 0;
    uint32_t height = 0;
};

struct ImageHost {
    static constexpr std::string_view kCapabilityName = "image.decode";
    virtual ~ImageHost() = default;

    // The image in `bytes` (JPEG, PNG...), scaled down to fit in maxSide x maxSide, or nullopt when it cannot be read.
    // Called from a worker thread of the element, possibly with other calls at the same time.
    virtual std::optional<RgbaImage> DecodeImage(const std::string& bytes, uint32_t maxSide) = 0;
};

// The optional host service behind Ampify.player.artwork: the cover of what plays now, as the system's media
// controls hold it (on Windows, the thumbnail of Apple Music's media session), files of one's own included.
struct ArtworkHost {
    static constexpr std::string_view kCapabilityName = "player.artwork";
    virtual ~ArtworkHost() = default;

    struct File {
        std::string contentType;  // "image/jpeg", "image/png"...
        std::string bytes;
    };

    // nullopt when nothing plays or the player gave no cover. Called from a worker thread of the element and may
    // wait a few seconds.
    virtual std::optional<File> CurrentArtwork() = 0;
};

// The optional host service behind Ampify.http.gifFromVideo and webpFromVideo: a short video (MP4, fragmented or not, as
// Apple Music's motion artwork) turned into an image that loops, for a service such as Discord that shows no video. The
// Windows host decodes with Media Foundation and encodes with WIC or libwebp (src/win/artwork/video_loop.*).
struct LoopHost {
    static constexpr std::string_view kCapabilityName = "video.loop";
    virtual ~LoopHost() = default;

    enum class Format { Gif, Webp };

    struct Options {
        Format format = Format::Gif;
        uint32_t quality = 85;   // of a WebP, from 0 to 100: low, still areas keep blocks of the pictures before
        uint32_t side = 200;     // the image fits in side x side pixels
        uint32_t fps = 10;       // frames a second
        uint32_t maxMs = 30000;  // the start of the video, at most this long
        std::function<bool()> stopped = [] { return false; };  // asked at each frame: nobody waits for the image any more
    };

    // The image's bytes, or nullopt with the reason in `error`. Called from a worker thread of the element, possibly with
    // other calls at the same time.
    virtual std::optional<std::string> LoopFromVideo(const std::string& video, const Options& options,
                                                    std::string* error) = 0;
};

}  // namespace ampify
