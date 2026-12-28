#include "clipboard.hpp"

#include <windows.h>

#include <chrono>
#include <cstring>
#include <limits>
#include <thread>

#include "../artwork/wic_image.hpp"
#include "win_common.hpp"

namespace ampify::win {

namespace {

// Another program may hold the clipboard for a moment (a clipboard manager reading what was just copied).
constexpr int kOpenTries = 5;
constexpr auto kOpenRetry = std::chrono::milliseconds(10);

bool OpenClipboardSoon(HWND owner) {
    for (int attempt = 0; attempt < kOpenTries; attempt++) {
        if (OpenClipboard(owner)) return true;
        std::this_thread::sleep_for(kOpenRetry);
    }
    return false;
}

// Closes the clipboard however the caller leaves.
struct OpenedClipboard {
    ~OpenedClipboard() { CloseClipboard(); }
};

// A block of memory for the clipboard, freed unless Windows takes it.
class Block {
public:
    explicit Block(size_t bytes) : m_memory(GlobalAlloc(GMEM_MOVEABLE, bytes)) {}
    Block(const void* data, size_t bytes) : Block(bytes) {
        Fill([&](void* target) { std::memcpy(target, data, bytes); });
    }
    ~Block() {
        if (m_memory) GlobalFree(m_memory);
    }
    Block(const Block&) = delete;
    Block& operator=(const Block&) = delete;

    template <typename Write>
    void Fill(Write write) {
        void* target = m_memory ? GlobalLock(m_memory) : nullptr;
        if (!target) return;
        write(target);
        GlobalUnlock(m_memory);
        m_filled = true;
    }
    bool filled() const { return m_filled; }

    // Once SetClipboardData succeeds the memory belongs to Windows.
    bool Give(UINT format) {
        if (!m_filled || !SetClipboardData(format, m_memory)) return false;
        m_memory = nullptr;
        return true;
    }

private:
    HGLOBAL m_memory;
    bool m_filled = false;
};

// The picture as CF_DIB wants it: a header, then the rows from the bottom up, blue first.
void WriteBitmap(const RgbaImage& image, void* target) {
    BITMAPINFOHEADER header{};
    header.biSize = sizeof header;
    header.biWidth = static_cast<LONG>(image.width);
    header.biHeight = static_cast<LONG>(image.height);
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    std::memcpy(target, &header, sizeof header);
    uint8_t* out = static_cast<uint8_t*>(target) + sizeof header;
    for (uint32_t row = image.height; row-- > 0;) {
        const uint8_t* in = image.pixels.data() + static_cast<size_t>(row) * image.width * 4;
        for (uint32_t column = 0; column < image.width; column++, in += 4, out += 4) {
            out[0] = in[2];
            out[1] = in[1];
            out[2] = in[0];
            out[3] = in[3];
        }
    }
}

}  // namespace

bool CopyTextToClipboard(void* owner, const std::string& utf8) {
    if (!owner) return false;
    std::wstring wide = FromUtf8(utf8);
    Block text(wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
    if (!text.filled() || !OpenClipboardSoon(static_cast<HWND>(owner))) return false;
    OpenedClipboard opened;
    return EmptyClipboard() && text.Give(CF_UNICODETEXT);
}

bool CopyPngToClipboard(void* owner, const std::string& png) {
    const std::optional<RgbaImage> image = DecodeWithWic(png, std::numeric_limits<uint32_t>::max());
    if (!owner || !image) return false;
    Block file(png.data(), png.size());
    Block bitmap(sizeof(BITMAPINFOHEADER) + image->pixels.size());
    bitmap.Fill([&](void* target) { WriteBitmap(*image, target); });
    if (!file.filled() || !bitmap.filled() || !OpenClipboardSoon(static_cast<HWND>(owner))) return false;
    OpenedClipboard opened;
    if (!EmptyClipboard()) return false;
    const bool whole = file.Give(RegisterClipboardFormatW(L"PNG"));
    return bitmap.Give(CF_DIB) || whole;
}

std::optional<std::string> ReadClipboardText() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboardSoon(nullptr)) return std::nullopt;
    OpenedClipboard opened;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data) return std::nullopt;
    const auto* text = static_cast<const wchar_t*>(GlobalLock(data));
    if (!text) return std::nullopt;
    // The block may be larger than the text: the text ends at its first null, and never past the block.
    const size_t limit = GlobalSize(data) / sizeof(wchar_t);
    std::string utf8 = ToUtf8(std::wstring_view(text, wcsnlen(text, limit)));
    GlobalUnlock(data);
    return utf8;
}

}  // namespace ampify::win
