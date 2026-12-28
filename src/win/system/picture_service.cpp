#include "picture_service.hpp"

#include <windows.h>
#include <shellapi.h>

#include "../../core/base/text_util.hpp"
#include "../../core/kit/output_files.hpp"
#include "../artwork/picture_painter.hpp"
#include "clipboard.hpp"

namespace ampify::win {

namespace {

// Opens the file's folder with the file selected.
void ShowInFolder(const std::filesystem::path& file) {
    const std::wstring chosen = L"/select,\"" + file.wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", chosen.c_str(), nullptr, SW_SHOWNORMAL);
}

}  // namespace

std::optional<std::string> PictureService::DrawPicture(const Picture& picture, const std::vector<std::string>& images,
                                                       std::string* error) {
    return PaintPicture(picture, images, error);
}

std::filesystem::path PictureService::PicturesFolder(const std::string& elementId) {
    return m_kit / "cache" / Utf8ToPath(elementId) / "pictures";
}

bool PictureService::CopyPicture(const std::string& png) { return CopyPngToClipboard(m_window(), png); }

bool PictureService::SavePicture(const std::string& elementId, const std::string& name, const std::string& png,
                                 std::string* error) {
    const std::filesystem::path output = m_kit / "output";
    if (!WriteOutputPicture(output, elementId, name, png, error)) return false;
    ShowInFolder(OutputFolder(output, elementId) / Utf8ToPath(name));
    return true;
}

}  // namespace ampify::win
