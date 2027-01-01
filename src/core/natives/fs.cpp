// Natives of the module fs (src/core/prelude/fs.cpp). Permission fs.output: the only write an element can make, a text
// file in <kit>\output\<id>\ (rules in src/core/kit/output_files.hpp). Permission fs.open: the text of a file the user
// picks in Windows' "Open" window.

#include "fs.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/json.hpp"
#include "../base/text_util.hpp"
#include "../kit/output_files.hpp"

namespace ampify {

namespace {

// Code page 1252 from 0x80 to 0x9F, the rest being Latin-1; 0 where it has no letter.
constexpr std::array<uint16_t, 32> kWindows1252 = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178};
constexpr uint32_t kUnreadable = 0xFFFD;

}  // namespace

std::string TextOfFile(std::string_view bytes) {
    const std::string read = TextAsUtf8(std::string(WithoutBom(bytes)));
    if (IsUtf8(read)) return read;
    std::string text;
    for (const char character : read) {
        const auto byte = static_cast<unsigned char>(character);
        const bool special = byte >= 0x80 && byte < 0xA0;
        const uint32_t code = special ? kWindows1252[byte - 0x80] : byte;
        AppendUtf8(text, code == 0 && special ? kUnreadable : code);
    }
    return text;
}

}  // namespace ampify

namespace ampify::natives {

namespace {

constexpr const char* kWriteTextName = "fs.writeText";
constexpr std::size_t kMaxTypes = 10;

// A file's extension without its dot.
bool IsFileType(const std::string& type) {
    return !type.empty() && type.size() <= 10 &&
           std::ranges::all_of(type, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; });
}

struct FsNatives : ScriptBridge {
    // native.fsWrite(name, text): true once written. A refused name or size throws; a disk failure returns false
    // with a journal line, so that a file held open by another program does not stop the element.
    AMPIFY_NATIVE(Write) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "fs.output", &failure)) return failure;
        std::string name = String(ctx, argc, argv, 0).value_or("");
        std::string text = String(ctx, argc, argv, 1).value_or("");
        if (!IsValidOutputName(name)) {
            return Throw(ctx, "TypeError", std::string(kWriteTextName) + ": name refused '" + name +
                                               "' (letters, digits, . _ -, and .txt, .json, .csv, .html or .xml)");
        }
        if (text.size() > kMaxOutputFileBytes) {
            return Throw(ctx, "RangeError",
                         std::string(kWriteTextName) + ": " + std::to_string(kMaxOutputFileBytes / 1024) + " KB at most");
        }
        OutputFilesHost* files = HostOf(ext).Capability<OutputFilesHost>();
        if (!files) return JS_FALSE;
        std::string error;
        if (!files->WriteOutputText(ext->id(), name, text, &error)) {
            JournalOf(ext).Write("[" + ext->id() + "] output file " + name + " not written: " + error);
            return JS_FALSE;
        }
        return JS_TRUE;
    }

    // native.fsOpen(typesJson): a request whose answer is {"name","text"}, or null when the user closes the window.
    AMPIFY_NATIVE(Open) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "fs.open", &failure)) return failure;
        OpenFileHost::Options options;
        const std::optional<Json> given = Json::Parse(String(ctx, argc, argv, 0).value_or(""));
        if (given && given->AsArray()) {
            for (const Json& type : *given->AsArray()) options.types.push_back(type.AsString() ? *type.AsString() : "");
        }
        if (options.types.size() > kMaxTypes || !std::ranges::all_of(options.types, IsFileType)) {
            return Throw(ctx, "TypeError", "fs.openText: types expects extensions without a dot, such as csv");
        }
        options.stopped = StoppedSinceNow(ext);
        OpenFileHost* files = HostOf(ext).Capability<OpenFileHost>();
        return RequestStarted(ctx, SubmitHttp(ext, [files, options = std::move(options)]() -> HttpResponse {
            if (!files) return {0, "this host opens no file"};
            std::string error;
            const std::optional<OpenFileHost::File> file = files->OpenFile(options, &error);
            if (!error.empty()) return {0, error};
            if (!file) return {200, "null"};
            return {200, Json(Json::Object{{"name", Json(file->name)}, {"text", Json(TextOfFile(file->bytes))}}).Dump()};
        }));
    }
};

}  // namespace

void DefineFs(api::NativeScope& scope) {
    scope.Function("fsWrite", FsNatives::Write, 2);
    scope.Function("fsOpen", FsNatives::Open, 1);
}

}  // namespace ampify::natives
