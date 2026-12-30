// ampify: command line of the Ampify. See docs/cli.md.

#include <iostream>
#include <string>
#include <vector>

#include "commands.hpp"
#include "platform.hpp"

int main(int argc, char** argv) {
    const std::vector<std::string> all = ampify::platform::Initialize(argc, argv);
    const std::vector<std::string> arguments(all.size() > 1 ? all.begin() + 1 : all.end(), all.end());
    return ampify::cli::Run(arguments, std::cin, std::cout, std::cerr);
}
