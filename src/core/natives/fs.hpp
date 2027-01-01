#pragma once

// The optional host services of the module fs. writeText (permission fs.output): the file goes to
// <kit>\output\<id>\<name> and nowhere else; the rules are in src/core/kit/output_files.hpp. openText (permission
// fs.open): the one file the user picks, and nothing about where it is.

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

struct OutputFilesHost {
    static constexpr std::string_view kCapabilityName = "fs.output";
    virtual ~OutputFilesHost() = default;

    // Writes through src/core/kit/output_files.hpp (WriteOutputFile). False with `error` in English on failure.
    virtual bool WriteOutputText(const std::string& elementId, const std::string& name, const std::string& text,
                                 std::string* error) = 0;
};

// A playlist or a history exported by another program stays far below.
inline constexpr std::size_t kMaxOpenedFileBytes = 16 * 1024 * 1024;

struct OpenFileHost {
    static constexpr std::string_view kCapabilityName = "fs.open";
    virtual ~OpenFileHost() = default;

    struct File {
        std::string name;  // without its folder
        std::string bytes;
    };
    struct Options {
        std::vector<std::string> types;  // "csv", "json"...; none for any file
        std::function<bool()> stopped;   // true once nobody waits for the file any more
    };
    // Shows Windows' "Open" window and reads the file the user picks. Nothing when they close it, or with `error` when the
    // file cannot be read. A worker thread, held until the window closes.
    virtual std::optional<File> OpenFile(const Options& options, std::string* error) = 0;
};

// The text of a file: UTF-8, or UTF-16 with its mark, or else the letters of Western Windows (code page 1252), which older
// programs still write.
std::string TextOfFile(std::string_view bytes);

}  // namespace ampify
