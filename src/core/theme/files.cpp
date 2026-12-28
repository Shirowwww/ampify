#include "files.hpp"

#include <fstream>
#include <sstream>
#include <system_error>

#include "../base/text_util.hpp"

namespace ampify::theme {

bool IsSafeRelativePath(std::string_view path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\') return false;
    if (path.find(':') != std::string_view::npos || path.find('\\') != std::string_view::npos) return false;
    if (!IsUtf8(path)) return false;  // a stylesheet saved in another encoding: no such name on disk

    // Reject any ".." segment, however it is spelled.
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string_view::npos) end = path.size();
        if (path.substr(start, end - start) == "..") return false;
        start = end + 1;
    }
    return true;
}

FolderFiles::FolderFiles(std::filesystem::path folder) : m_folder(std::move(folder)) {}

std::optional<std::string> FolderFiles::Read(std::string_view path) {
    if (!IsSafeRelativePath(path)) return std::nullopt;
    std::optional<std::string> bytes = ReadWholeFile(Resolve(path));
    if (!bytes) return std::nullopt;
    return TextAsUtf8(std::move(*bytes));  // Notepad's "UTF-16 LE" and PowerShell 5's `>`
}

bool FolderFiles::Exists(std::string_view path) {
    if (!IsSafeRelativePath(path)) return false;

    std::error_code error;
    return std::filesystem::is_regular_file(Resolve(path), error);
}

std::filesystem::path FolderFiles::Resolve(std::string_view path) const {
    return m_folder / Utf8ToPath(path);  // the theme writes it in UTF-8: url("배경.png")
}

}  // namespace ampify::theme
