#pragma once

// An image that loops, written a frame at a time: what video_loop.cpp makes of a video.

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ampify::win {

// The image reaches JavaScript in base64, which the answer, its parsed object and an upload form each copy: above this
// they would pass the 32 MB an extension has.
constexpr size_t kMaxLoopBytes = size_t{3} << 20;

// A frame of the video: top-down BGRA, its alpha unused.
struct VideoFrame {
    std::vector<BYTE>& bgra;
    UINT width;
    UINT height;
};

// One image, on the thread that made it, where COM is started.
class LoopWriter {
public:
    virtual ~LoopWriter() = default;

    // The image's size, which every frame is scaled to.
    virtual bool Open(UINT width, UINT height) = 0;
    // The next frame, shown from `from` to `until`, in seconds since the first.
    virtual bool Add(const VideoFrame& frame, double from, double until) = 0;
    // True once it is known to pass kMaxLoopBytes: asked after each frame, before the next one grows it.
    virtual bool TooLarge() const = 0;
    // The image's bytes, or nullopt when it could not be finished.
    virtual std::optional<std::string> Finish() = 0;
};

std::unique_ptr<LoopWriter> MakeGifWriter();
// `quality` goes from 0 to 100, as libwebp counts it.
std::unique_ptr<LoopWriter> MakeWebpWriter(float quality);

// The frame at the image's size, null when it could not be scaled. It reads the frame's pixels as it is read itself.
Microsoft::WRL::ComPtr<IWICBitmapScaler> ScaledFrame(IWICImagingFactory* factory, const VideoFrame& frame, UINT width,
                                                     UINT height);

}  // namespace ampify::win
