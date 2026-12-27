#include "loop_writer.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::win {

namespace {

using Microsoft::WRL::ComPtr;

bool SetBytes(IWICMetadataQueryWriter* writer, const wchar_t* name, const UCHAR* bytes, ULONG count) {
    PROPVARIANT value;
    PropVariantInit(&value);
    value.vt = VT_UI1 | VT_VECTOR;
    value.caub.cElems = count;
    value.caub.pElems = const_cast<UCHAR*>(bytes);
    return SUCCEEDED(writer->SetMetadataByName(name, &value));
}

bool SetShort(IWICMetadataQueryWriter* writer, const wchar_t* name, USHORT number) {
    PROPVARIANT value;
    PropVariantInit(&value);
    value.vt = VT_UI2;
    value.uiVal = number;
    return SUCCEEDED(writer->SetMetadataByName(name, &value));
}

// Writes the GIF a frame at a time, each with its own 256 colours, which suits a video's changing pictures.
class GifWriter final : public LoopWriter {
public:
    bool Open(UINT width, UINT height) override {
        m_width = width;
        m_height = height;
        ComPtr<IWICMetadataQueryWriter> global;
        constexpr UCHAR kApplication[] = {'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0'};
        constexpr UCHAR kLoopForEver[] = {3, 1, 0, 0, 0};  // a sub-block of 3 bytes: 1, then 0 repeats (two bytes)
        bool opened = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                                 IID_PPV_ARGS(m_factory.GetAddressOf()))) &&
                      SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, m_stream.GetAddressOf())) &&
                      SUCCEEDED(m_factory->CreateEncoder(GUID_ContainerFormatGif, nullptr, m_encoder.GetAddressOf())) &&
                      SUCCEEDED(m_encoder->Initialize(m_stream.Get(), WICBitmapEncoderNoCache)) &&
                      SUCCEEDED(m_encoder->GetMetadataQueryWriter(global.GetAddressOf())) &&
                      SetBytes(global.Get(), L"/appext/application", kApplication, sizeof kApplication) &&
                      SetBytes(global.Get(), L"/appext/data", kLoopForEver, sizeof kLoopForEver);
        if (opened) {
            // The logical screen takes the first frame's size when it is not given: given, but not required.
            SetShort(global.Get(), L"/logscrdesc/Width", static_cast<USHORT>(width));
            SetShort(global.Get(), L"/logscrdesc/Height", static_cast<USHORT>(height));
        }
        return opened;
    }

    // A GIF counts in hundredths of a second: the delays alternate (12 and 13 for 8 a second) to keep the pace.
    bool Add(const VideoFrame& video, double, double until) override {
        const auto delay = static_cast<USHORT>(std::clamp(std::round(until * 100 - m_shown), 1.0, 65535.0));
        m_shown += delay;
        ComPtr<IWICBitmapScaler> scaler = ScaledFrame(m_factory.Get(), video, m_width, m_height);
        ComPtr<IWICPalette> palette;
        if (!scaler || FAILED(m_factory->CreatePalette(palette.GetAddressOf())) ||
            FAILED(palette->InitializeFromBitmap(scaler.Get(), 256, FALSE))) {
            return false;
        }
        ComPtr<IWICFormatConverter> indexed;
        if (FAILED(m_factory->CreateFormatConverter(indexed.GetAddressOf())) ||
            FAILED(indexed->Initialize(scaler.Get(), GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeErrorDiffusion,
                                       palette.Get(), 0.0, WICBitmapPaletteTypeCustom))) {
            return false;
        }
        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> properties;
        ComPtr<IWICMetadataQueryWriter> about;
        WICPixelFormatGUID format = GUID_WICPixelFormat8bppIndexed;
        return SUCCEEDED(m_encoder->CreateNewFrame(frame.GetAddressOf(), properties.GetAddressOf())) &&
               SUCCEEDED(frame->Initialize(properties.Get())) && SUCCEEDED(frame->SetSize(m_width, m_height)) &&
               SUCCEEDED(frame->SetPixelFormat(&format)) && format == GUID_WICPixelFormat8bppIndexed &&
               SUCCEEDED(frame->SetPalette(palette.Get())) &&
               SUCCEEDED(frame->GetMetadataQueryWriter(about.GetAddressOf())) &&
               SetShort(about.Get(), L"/grctlext/Delay", delay) &&
               SUCCEEDED(frame->WriteSource(indexed.Get(), nullptr)) && SUCCEEDED(frame->Commit());
    }

    bool TooLarge() const override {
        STATSTG about{};
        return FAILED(m_stream->Stat(&about, STATFLAG_NONAME)) || about.cbSize.QuadPart > kMaxLoopBytes;
    }

    std::optional<std::string> Finish() override {
        STATSTG about{};
        LARGE_INTEGER start{};
        if (FAILED(m_encoder->Commit()) || FAILED(m_stream->Stat(&about, STATFLAG_NONAME)) ||
            about.cbSize.QuadPart > kMaxLoopBytes || FAILED(m_stream->Seek(start, STREAM_SEEK_SET, nullptr))) {
            return std::nullopt;
        }
        std::string bytes(static_cast<size_t>(about.cbSize.QuadPart), '\0');
        ULONG read = 0;
        if (FAILED(m_stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read)) || read != bytes.size()) {
            return std::nullopt;
        }
        return bytes;
    }

private:
    ComPtr<IWICImagingFactory> m_factory;
    ComPtr<IStream> m_stream;
    ComPtr<IWICBitmapEncoder> m_encoder;
    UINT m_width = 0;
    UINT m_height = 0;
    double m_shown = 0;  // hundredths given so far
};

}  // namespace

ComPtr<IWICBitmapScaler> ScaledFrame(IWICImagingFactory* factory, const VideoFrame& frame, UINT width, UINT height) {
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(factory->CreateBitmapFromMemory(frame.width, frame.height, GUID_WICPixelFormat32bppBGR, frame.width * 4,
                                               static_cast<UINT>(frame.bgra.size()), frame.bgra.data(),
                                               bitmap.GetAddressOf())) ||
        FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())) ||
        FAILED(scaler->Initialize(bitmap.Get(), width, height, WICBitmapInterpolationModeFant))) {
        return nullptr;
    }
    return scaler;
}

std::unique_ptr<LoopWriter> MakeGifWriter() { return std::make_unique<GifWriter>(); }

}  // namespace ampify::win
