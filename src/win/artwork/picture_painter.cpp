#include "picture_painter.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite_1.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <mutex>

#include "../system/win_common.hpp"

namespace ampify::win {

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT kMaxSourceSide = 8192;  // as DecodeWithWic: a larger source is refused before its pixels are decoded
constexpr float kWinDpi = 96;          // one unit is one pixel
constexpr double kDisplaySize = 28;    // from here on, the cut of the font made for large text

// The functions of d2d1.dll and dwrite.dll, loaded when a first picture is drawn: no process pays for them before.
struct DrawApi {
    HRESULT(WINAPI* createD2d)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS*, void**) = nullptr;
    HRESULT(WINAPI* createDWrite)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**) = nullptr;
};

template <typename F>
void Load(const wchar_t* library, const char* name, F* slot) {
    HMODULE module = LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    *slot = module ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
}

const DrawApi& Api() {
    static DrawApi api;
    static std::once_flag once;
    std::call_once(once, [] {
        Load(L"d2d1.dll", "D2D1CreateFactory", &api.createD2d);
        Load(L"dwrite.dll", "DWriteCreateFactory", &api.createDWrite);
    });
    return api;
}

D2D1_COLOR_F Color(const uirender::Rgba& color) {
    return {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
}

D2D1_RECT_F Area(const PictureItem& item) {
    const auto x = static_cast<float>(item.x);
    const auto y = static_cast<float>(item.y);
    return {x, y, x + static_cast<float>(item.width), y + static_cast<float>(item.height)};
}

// The part of an image of `source` that fills `target` without stretching it: its middle.
D2D1_RECT_F Middle(D2D1_SIZE_F source, const D2D1_RECT_F& target) {
    const float wanted = (target.right - target.left) / (target.bottom - target.top);
    const float width = std::min(source.width, source.height * wanted);
    const float height = std::min(source.height, source.width / wanted);
    const float left = (source.width - width) / 2;
    const float top = (source.height - height) / 2;
    return {left, top, left + width, top + height};
}

class Painter {
public:
    // False when Windows refuses one of the pieces.
    bool Start(int width, int height) {
        const DrawApi& api = Api();
        if (!api.createD2d || !api.createDWrite) return false;
        const D2D1_FACTORY_OPTIONS options{};
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wic))) ||
            FAILED(api.createD2d(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), &options,
                                 reinterpret_cast<void**>(m_d2d.GetAddressOf()))) ||
            FAILED(api.createDWrite(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
                                    reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()))) ||
            FAILED(m_wic->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height), GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapCacheOnLoad, &m_bitmap))) {
            return false;
        }
        const D2D1_RENDER_TARGET_PROPERTIES software{
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED},
            kWinDpi, kWinDpi, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
        if (FAILED(m_d2d->CreateWicBitmapRenderTarget(m_bitmap.Get(), software, &m_target))) return false;
        m_target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);  // no coloured edges in a picture sent around
        FindFonts();
        return true;
    }

    bool Paint(const Picture& picture, const std::vector<std::string>& images) {
        m_target->BeginDraw();
        const D2D1_RECT_F whole{0, 0, static_cast<float>(picture.width), static_cast<float>(picture.height)};
        if (ComPtr<ID2D1Brush> background = Fill(picture.background, whole)) m_target->FillRectangle(whole, background.Get());
        for (std::size_t i = 0; i < picture.items.size(); i++) {
            const PictureItem& item = picture.items[i];
            if (item.kind == PictureItem::Kind::Text) Text(item);
            else if (item.kind == PictureItem::Kind::Box) Box(item);
            else if (i < images.size()) Image(item, images[i]);
        }
        return SUCCEEDED(m_target->EndDraw());
    }

    std::optional<std::string> Png() {
        ComPtr<IStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
            FAILED(m_wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
            FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
            FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
            FAILED(frame->WriteSource(m_bitmap.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
            return std::nullopt;
        }
        STATSTG about{};
        HGLOBAL memory = nullptr;
        if (FAILED(stream->Stat(&about, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream.Get(), &memory))) return std::nullopt;
        const void* bytes = GlobalLock(memory);
        if (!bytes) return std::nullopt;
        std::string png(static_cast<const char*>(bytes), static_cast<std::size_t>(about.cbSize.QuadPart));
        GlobalUnlock(memory);
        return png;
    }

private:
    // Windows 11's font, or the one before it.
    void FindFonts() {
        ComPtr<IDWriteFontCollection> fonts;
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(m_dwrite->GetSystemFontCollection(&fonts))) fonts->FindFamilyName(L"Segoe UI Variable Display", &index, &exists);
        m_display = exists ? L"Segoe UI Variable Display" : L"Segoe UI";
        m_text = exists ? L"Segoe UI Variable Text" : L"Segoe UI";
    }

    ComPtr<ID2D1Brush> Fill(const uirender::Background& fill, const D2D1_RECT_F& area) {
        ComPtr<ID2D1Brush> brush;
        if (!fill.gradient) {
            ComPtr<ID2D1SolidColorBrush> plain;
            m_target->CreateSolidColorBrush(Color(fill.color), D2D1_BRUSH_PROPERTIES{1, IdentityMatrix()}, &plain);
            plain.As(&brush);
            return brush;
        }
        const D2D1_GRADIENT_STOP stops[] = {{0, Color(fill.color)}, {1, Color(fill.end)}};
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> gradient;
        if (FAILED(m_target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &collection)) ||
            FAILED(m_target->CreateLinearGradientBrush({{area.left, area.top}, {area.left, area.bottom}},
                                                       D2D1_BRUSH_PROPERTIES{1, IdentityMatrix()}, collection.Get(), &gradient))) {
            return nullptr;
        }
        gradient.As(&brush);
        return brush;
    }

    static D2D1_MATRIX_3X2_F IdentityMatrix() { return {{{1, 0, 0, 1, 0, 0}}}; }

    void FillArea(const PictureItem& item, ID2D1Brush* brush) {
        const auto radius = static_cast<float>(item.cornerRadius);
        if (radius > 0) m_target->FillRoundedRectangle(D2D1_ROUNDED_RECT{Area(item), radius, radius}, brush);
        else m_target->FillRectangle(Area(item), brush);
    }

    void Box(const PictureItem& item) {
        if (ComPtr<ID2D1Brush> brush = Fill(item.fill, Area(item))) FillArea(item, brush.Get());
    }

    ComPtr<ID2D1Bitmap> Decoded(const std::string& file) {
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        ComPtr<ID2D1Bitmap> bitmap;
        UINT width = 0;
        UINT height = 0;
        if (file.empty() || FAILED(m_wic->CreateStream(&stream)) ||
            FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(file.data())), static_cast<DWORD>(file.size()))) ||
            FAILED(m_wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0 ||
            width > kMaxSourceSide || height > kMaxSourceSide || FAILED(m_wic->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                         WICBitmapPaletteTypeCustom)) ||
            FAILED(m_target->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &bitmap))) {
            return nullptr;
        }
        return bitmap;
    }

    void Image(const PictureItem& item, const std::string& file) {
        const ComPtr<ID2D1Bitmap> bitmap = Decoded(file);
        if (!bitmap) return;
        const D2D1_RECT_F area = Area(item);
        const D2D1_RECT_F part = Middle(bitmap->GetSize(), area);
        if (item.cornerRadius <= 0) {
            m_target->DrawBitmap(bitmap.Get(), area, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, part);
            return;
        }
        // Rounded: the image is the brush of its area, brought to the area's size and place.
        const float scale = (area.right - area.left) / (part.right - part.left);
        const D2D1_MATRIX_3X2_F place{{{scale, 0, 0, scale, area.left - part.left * scale, area.top - part.top * scale}}};
        ComPtr<ID2D1BitmapBrush> brush;
        if (FAILED(m_target->CreateBitmapBrush(bitmap.Get(),
                                               D2D1_BITMAP_BRUSH_PROPERTIES{D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR},
                                               D2D1_BRUSH_PROPERTIES{1, place}, &brush))) {
            return;
        }
        FillArea(item, brush.Get());
    }

    // The text on `maxLines` lines at most, cut with "…" when it needs more.
    ComPtr<IDWriteTextLayout> LaidOut(const PictureItem& item) {
        const std::wstring text = FromUtf8(item.text);
        const auto size = static_cast<float>(item.size);
        ComPtr<IDWriteTextFormat> format;
        ComPtr<IDWriteTextLayout> layout;
        wchar_t locale[LOCALE_NAME_MAX_LENGTH] = L"en-us";
        GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);
        if (FAILED(m_dwrite->CreateTextFormat(item.size >= kDisplaySize ? m_display : m_text, nullptr,
                                              static_cast<DWRITE_FONT_WEIGHT>(item.weight), DWRITE_FONT_STYLE_NORMAL,
                                              DWRITE_FONT_STRETCH_NORMAL, size, locale, &format))) {
            return nullptr;
        }
        format->SetWordWrapping(item.maxLines == 1 ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_WRAP);
        if (item.align == "center") format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        if (item.align == "right") format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        ComPtr<IDWriteInlineObject> dots;
        const DWRITE_TRIMMING cut{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (SUCCEEDED(m_dwrite->CreateEllipsisTrimmingSign(format.Get(), &dots))) format->SetTrimming(&cut, dots.Get());
        const float room = size * kMostLineHeight * static_cast<float>(item.maxLines);
        if (FAILED(m_dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(),
                                              static_cast<float>(item.width), room, &layout))) {
            return nullptr;
        }
        ComPtr<IDWriteTextLayout1> spaced;
        if (item.spacing != 0 && SUCCEEDED(layout.As(&spaced))) {
            spaced->SetCharacterSpacing(0, static_cast<float>(item.spacing), 0, {0, static_cast<UINT32>(text.size())});
        }
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0;
        layout->GetLineMetrics(&line, 1, &lines);  // the first line's height, whatever the count of lines says
        if (line.height > 0) layout->SetMaxHeight(line.height * static_cast<float>(item.maxLines) + 1);
        return layout;
    }

    void Text(const PictureItem& item) {
        const ComPtr<IDWriteTextLayout> layout = LaidOut(item);
        ComPtr<ID2D1SolidColorBrush> brush;
        m_target->CreateSolidColorBrush(Color(item.color), D2D1_BRUSH_PROPERTIES{1, IdentityMatrix()}, &brush);
        if (!layout || !brush) return;
        m_target->DrawTextLayout({static_cast<float>(item.x), static_cast<float>(item.y)}, layout.Get(), brush.Get(),
                                 D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);  // else an emoji is a plain outline
    }

    static constexpr float kMostLineHeight = 2;  // of the size: more than any script of Segoe UI and its fallbacks takes

    ComPtr<IWICImagingFactory> m_wic;
    ComPtr<ID2D1Factory> m_d2d;
    ComPtr<IDWriteFactory> m_dwrite;
    ComPtr<IWICBitmap> m_bitmap;
    ComPtr<ID2D1RenderTarget> m_target;
    const wchar_t* m_display = L"Segoe UI";
    const wchar_t* m_text = L"Segoe UI";
};

std::optional<std::string> Painted(const Picture& picture, const std::vector<std::string>& images) {
    Painter painter;
    if (!painter.Start(picture.width, picture.height) || !painter.Paint(picture, images)) return std::nullopt;
    return painter.Png();
}

}  // namespace

std::optional<std::string> PaintPicture(const Picture& picture, const std::vector<std::string>& images, std::string* error) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::optional<std::string> png;
    if (SUCCEEDED(com) || com == RPC_E_CHANGED_MODE) png = Painted(picture, images);  // its COM objects are gone before the apartment
    if (SUCCEEDED(com)) CoUninitialize();
    if (!png && error) *error = "Windows could not draw the picture";
    return png;
}

}  // namespace ampify::win
