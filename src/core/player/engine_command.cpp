#include "engine_command.hpp"

#include <charconv>
#include <utility>
#include <vector>

namespace ampify::engine {

using airplay::Plist;

namespace {

std::string ToHex(std::string_view bytes) {
    constexpr char kDigits[] = "0123456789ABCDEF";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const char character : bytes) {
        const auto byte = static_cast<unsigned char>(character);
        text += {kDigits[byte >> 4], kDigits[byte & 15]};
    }
    return text;
}

}  // namespace

std::string CommandText(const Command& command, int64_t commandId) {
    std::vector<std::pair<std::string, Plist>> entries = {{"cid", Plist::Int(commandId)},
                                                          {"subsystem-id", Plist::Int(command.subsystem)},
                                                          {"command-id", Plist::Int(command.command)}};
    if (command.library) entries.emplace_back("dbid", Plist::Int(*command.library));
    if (command.parameters) entries.emplace_back("command-params", *command.parameters);
    return ToHex(airplay::EncodePlist(Plist::Dict(std::move(entries))));
}

std::optional<Plist> ReadAnswer(std::string_view answer) {
    std::string bytes(answer.size() / 2, '\0');
    for (std::size_t i = 0; i < bytes.size(); i++) {
        unsigned char byte = 0;
        const char* digits = answer.data() + i * 2;
        if (std::from_chars(digits, digits + 2, byte, 16).ptr != digits + 2) return std::nullopt;
        bytes[i] = static_cast<char>(byte);
    }
    return airplay::DecodePlist(bytes);
}

std::optional<int64_t> ErrorIn(const Plist& answer) {
    const Plist* error = answer.Find("err");
    if (!error || error->type != Plist::Type::Integer) return std::nullopt;
    return error->integer;
}

const Plist* Path(const Plist* dictionary, std::initializer_list<std::string_view> names) {
    for (std::string_view name : names) dictionary = dictionary ? dictionary->Find(name) : nullptr;
    return dictionary;
}

std::string TextOf(const Plist* value) {
    return value && value->type == Plist::Type::String ? value->bytes : std::string();
}

}  // namespace ampify::engine
