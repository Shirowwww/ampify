// ampify: command line of the Ampify. See docs/cli.md.

#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "../core/base/text_util.hpp"
#include "commands.hpp"
#include "messages.hpp"
#include "platform.hpp"

int main(int argc, char** argv) {
    std::vector<std::string> all = ampify::platform::Initialize(argc, argv);
    std::vector<std::string> arguments(all.size() > 1 ? all.begin() + 1 : all.end(), all.end());

    std::string error;
    std::optional<ampify::cli::Options> options = ampify::cli::ParseOptions(arguments, error);
    if (!options) {
        std::cerr << ampify::cli::Tr("prefix") << error << "\n" << ampify::cli::Tr("helpHint") << "\n";
        return 2;
    }
    // What no command foresees, such as a TEMP folder that is gone, is said: uncaught, it would end ampify without a word.
    try {
        return ampify::cli::Execute(*options, std::cin, std::cout, std::cerr);
    } catch (const std::filesystem::filesystem_error& failure) {
        std::cerr << ampify::cli::Tr("prefix") << "cannot use " << ampify::PathToUtf8(failure.path1()) << " (code "
                  << failure.code().value() << ")\n";
    } catch (const std::exception& failure) {
        std::cerr << ampify::cli::Tr("prefix") << failure.what() << "\n";
    }
    return 1;
}
