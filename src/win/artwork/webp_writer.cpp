#include "loop_writer.hpp"

#include <webp/encode.h>
#include <webp/mux.h>

#include <cmath>
#include <mutex>

namespace ampify::win {

namespace {

using Microsoft::WRL::ComPtr;

// libwebp chooses its functions for the processor at their first use, without a lock on Windows: one call at a time.
std::mutex g_libwebp;

struct EncoderDeleter {
    void operator()(WebPAnimEncoder* encoder) const { WebPAnimEncoderDelete(encoder); }
};

struct Picture : WebPPicture {
    Picture() : ready(WebPPictureInit(this) != 0) {}
    ~Picture() { WebPPictureFree(this); }
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;
    bool ready;
};

struct Assembled : WebPData {
    Assembled() { WebPDataInit(this); }
    ~Assembled() { WebPDataClear(this); }
    Assembled(const Assembled&) = delete;
    Assembled& operator=(const Assembled&) = delete;
};

int Milliseconds(double seconds) { return static_cast<int>(std::lround(seconds * 1000)); }

// Keeps only what changes from one picture to the next, unlike the GIF: the video's own pace costs little more.
class WebpWriter final : public LoopWriter {
public:
    explicit WebpWriter(float quality) : m_quality(quality) {}

    bool Open(UINT width, UINT height) override {
        std::lock_guard<std::mutex> guard(g_libwebp);
        m_width = width;
        m_height = height;
        m_pixels.resize(static_cast<size_t>(width) * height * 4);
        WebPAnimEncoderOptions options;  // it loops for ever unless told otherwise
        if (!WebPConfigPreset(&m_config, WEBP_PRESET_DEFAULT, m_quality) || !WebPAnimEncoderOptionsInit(&options)) {
            return false;
        }
        m_encoder.reset(WebPAnimEncoderNew(static_cast<int>(width), static_cast<int>(height), &options));
        return m_encoder && SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                                       IID_PPV_ARGS(m_factory.GetAddressOf())));
    }

    bool Add(const VideoFrame& video, double from, double until) override {
        ComPtr<IWICBitmapScaler> scaler = ScaledFrame(m_factory.Get(), video, m_width, m_height);
        if (!scaler ||
            FAILED(scaler->CopyPixels(nullptr, m_width * 4, static_cast<UINT>(m_pixels.size()), m_pixels.data()))) {
            return false;
        }
        std::lock_guard<std::mutex> guard(g_libwebp);
        Picture picture;
        if (!picture.ready) return false;
        picture.use_argb = 1;
        picture.width = static_cast<int>(m_width);
        picture.height = static_cast<int>(m_height);
        m_until = until;
        return WebPPictureImportBGRX(&picture, m_pixels.data(), static_cast<int>(m_width * 4)) &&
               WebPAnimEncoderAdd(m_encoder.get(), &picture, Milliseconds(from), &m_config);
    }

    // libwebp only tells the size once the image is put together.
    bool TooLarge() const override { return false; }

    std::optional<std::string> Finish() override {
        std::lock_guard<std::mutex> guard(g_libwebp);
        Assembled image;
        if (!WebPAnimEncoderAdd(m_encoder.get(), nullptr, Milliseconds(m_until), nullptr) ||
            !WebPAnimEncoderAssemble(m_encoder.get(), &image)) {
            return std::nullopt;
        }
        return std::string(reinterpret_cast<const char*>(image.bytes), image.size);
    }

private:
    float m_quality;
    WebPConfig m_config{};
    std::unique_ptr<WebPAnimEncoder, EncoderDeleter> m_encoder;
    ComPtr<IWICImagingFactory> m_factory;
    std::vector<BYTE> m_pixels;
    UINT m_width = 0;
    UINT m_height = 0;
    double m_until = 0;
};

}  // namespace

std::unique_ptr<LoopWriter> MakeWebpWriter(float quality) { return std::make_unique<WebpWriter>(quality); }

}  // namespace ampify::win
