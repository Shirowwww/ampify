#include "output_files.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <system_error>

#include "../base/text_util.hpp"

namespace ampify {

namespace {

// What an element may write, in the order a refusal names them.
constexpr std::string_view kExtensions[] = {"txt", "json", "csv", "html", "xml"};
constexpr std::string_view kPictureExtension = "png";

// ".txt, .json, ... or .xml"
std::string ExtensionList() {
    std::string list;
    for (size_t i = 0; i < std::size(kExtensions); i++) {
        if (i > 0) list += i + 1 == std::size(kExtensions) ? " or " : ", ";
        list += "." + std::string(kExtensions[i]);
    }
    return list;
}

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

std::string ExtensionOf(std::string_view name) {
    const size_t dot = name.rfind('.');
    return dot == std::string_view::npos || dot == 0 ? std::string() : ToLowerAscii(name.substr(dot + 1));
}

// A plain file name, whatever its extension.
bool IsPlainName(std::string_view name) {
    if (name.empty() || name.size() > 64) return false;
    if (!std::isalnum(static_cast<unsigned char>(name.front()))) return false;
    for (char c : name) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '_' && c != '-') return false;
    }
    if (name.find("..") != std::string_view::npos) return false;
    std::string stem = ToLowerAscii(name.substr(0, name.find('.')));
    // Windows gives these names to devices, whatever the extension.
    static const char* const kReserved[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2", "com3", "com4",
                                            "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3",
                                            "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
    for (const char* reserved : kReserved) {
        if (stem == reserved) return false;
    }
    return true;
}

// Writes `bytes` in the element's folder, which holds at most `most` files of that kind (a picture, or a text).
bool Write(const std::filesystem::path& outputRoot, std::string_view elementId, std::string_view name,
           std::string_view bytes, size_t most, std::string* error) {
    std::error_code ec;
    std::filesystem::path folder = OutputFolder(outputRoot, elementId);
    std::filesystem::create_directories(folder, ec);
    if (ec) return Fail(error, "cannot create the output folder");
    std::filesystem::path target = folder / Utf8ToPath(name);

    if (!std::filesystem::exists(target, ec)) {
        const bool picture = IsValidPictureName(name);
        size_t count = 0;
        for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
            const std::string extension = ExtensionOf(PathToUtf8(entry.path().filename()));
            if (entry.is_regular_file(ec) && extension != "tmp" && (extension == kPictureExtension) == picture) count++;
        }
        if (count >= most) return Fail(error, "too many output files (" + std::to_string(most) + " at most)");
    }

    switch (WriteFileAtomically(target, bytes)) {
        case WriteResult::CannotWrite: return Fail(error, "cannot write in the output folder");
        case WriteResult::CannotReplace: return Fail(error, "output file in use by another program");
        case WriteResult::Written: break;
    }
    return true;
}

}  // namespace

bool IsValidOutputName(std::string_view name) {
    return IsPlainName(name) && std::find(std::begin(kExtensions), std::end(kExtensions), ExtensionOf(name)) != std::end(kExtensions);
}

bool IsValidPictureName(std::string_view name) { return IsPlainName(name) && ExtensionOf(name) == kPictureExtension; }

std::filesystem::path OutputFolder(const std::filesystem::path& outputRoot, std::string_view elementId) {
    return outputRoot / Utf8ToPath(elementId);
}

bool WriteOutputFile(const std::filesystem::path& outputRoot, std::string_view elementId, std::string_view name,
                     std::string_view text, std::string* error) {
    if (!IsValidOutputName(name)) {
        return Fail(error, "file name refused: '" + std::string(name) +
                               "' (letters, digits, . _ -, and " + ExtensionList() + ")");
    }
    if (text.size() > kMaxOutputFileBytes) return Fail(error, "text too long (" + std::to_string(kMaxOutputFileBytes / 1024) + " KB at most)");

    return Write(outputRoot, elementId, name, text, kMaxOutputFilesPerElement, error);
}

bool WriteOutputPicture(const std::filesystem::path& outputRoot, std::string_view elementId, std::string_view name,
                        std::string_view png, std::string* error) {
    if (!IsValidPictureName(name)) return Fail(error, "picture name refused: '" + std::string(name) + "'");
    if (png.size() > kMaxOutputPictureBytes) return Fail(error, "picture too large");
    return Write(outputRoot, elementId, name, png, kMaxOutputPicturesPerElement, error);
}

}  // namespace ampify
