#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "cli/cli_server.hpp"
#include "test.hpp"

namespace {

// The tests write under the temporary folder, by fixed names: each run gets a folder of its own there, or two at once
// would write into each other's files.
class OwnTemporaryFolder {
public:
    OwnTemporaryFolder() {
#ifdef _WIN32
        const int process = _getpid();
#else
        const int process = getpid();
#endif
        m_folder = std::filesystem::temp_directory_path() / ("ampify-tests-" + std::to_string(process));
        std::filesystem::create_directories(m_folder);
#ifdef _WIN32
        _wputenv_s(L"TMP", m_folder.c_str());
        _wputenv_s(L"TEMP", m_folder.c_str());
#else
        setenv("TMPDIR", m_folder.c_str(), 1);
#endif
    }
    ~OwnTemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(m_folder, ignored);
    }
    OwnTemporaryFolder(const OwnTemporaryFolder&) = delete;
    OwnTemporaryFolder& operator=(const OwnTemporaryFolder&) = delete;

private:
    std::filesystem::path m_folder;
};

struct Options {
    std::vector<std::string_view> names;  // run only the cases whose name contains one of these; empty runs all
    size_t shard = 0;                     // of `shards`: every shards-th case, so slow neighbours spread out
    size_t shards = 1;
    size_t slowest = 0;  // how many of the slowest cases to print
};

std::optional<size_t> Number(std::string_view text) {
    size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    return value;
}

// Empty on an argument it does not know: a mistyped option must not pass for a run of everything.
std::optional<Options> ParseOptions(int count, char** arguments) {
    Options options;
    for (int i = 1; i < count; i++) {
        const std::string_view argument = arguments[i];
        if (argument.starts_with("--shard=")) {
            const std::string_view value = argument.substr(8);
            const size_t slash = value.find('/');
            if (slash == std::string_view::npos) return std::nullopt;
            const auto shard = Number(value.substr(0, slash));
            const auto shards = Number(value.substr(slash + 1));
            if (!shard || !shards || *shard < 1 || *shard > *shards) return std::nullopt;
            options.shard = *shard - 1;
            options.shards = *shards;
        } else if (argument.starts_with("--slowest=")) {
            const auto slowest = Number(argument.substr(10));
            if (!slowest) return std::nullopt;
            options.slowest = *slowest;
        } else if (argument.starts_with("-")) {
            return std::nullopt;
        } else {
            options.names.push_back(argument);
        }
    }
    return options;
}

std::vector<const ampify::test::Case*> Selected(const Options& options) {
    std::vector<const ampify::test::Case*> selected;
    size_t matching = 0;
    for (const ampify::test::Case& test : ampify::test::Cases()) {
        const bool named = options.names.empty() || std::ranges::any_of(options.names, [&](std::string_view name) {
            return test.name.find(name) != std::string::npos;
        });
        if (named && matching++ % options.shards == options.shard) selected.push_back(&test);
    }
    return selected;
}

}  // namespace

int main(int count, char** arguments) {
    if (count == 2 && std::string_view(arguments[1]) == "--serve-cli") return ampify::test::ServeCli();
    const std::optional<Options> options = ParseOptions(count, arguments);
    if (!options) {
        std::cerr << "usage: ampify_tests [--shard=<i>/<n>] [--slowest=<n>] [part of a case name...]\n";
        return 2;
    }
    const std::vector<const ampify::test::Case*> selected = Selected(*options);
    if (selected.empty()) {
        std::cerr << "no test case matches\n";
        return 2;
    }

    const OwnTemporaryFolder own;
    int passed = 0;
    int skipped = 0;
    std::vector<std::pair<double, std::string>> times;
    for (const ampify::test::Case* selectedCase : selected) {
        const ampify::test::Case& test = *selectedCase;
        const int failuresBefore = ampify::test::Failures();
        const auto start = std::chrono::steady_clock::now();
        bool ran = true;
        try {
            test.run();
        } catch (const ampify::test::StopCase&) {
            // REQUIRE already reported the failure
        } catch (const ampify::test::SkipCase& skip) {
            std::cerr << "SKIPPED: " << test.name << ": " << skip.reason << '\n';
            ran = false;
        } catch (const std::exception& error) {
            ampify::test::ReportFailure(test.name.c_str(), 0, std::string("exception: ") + error.what());
        } catch (...) {
            ampify::test::ReportFailure(test.name.c_str(), 0, "unknown exception");
        }
        times.emplace_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), test.name);

        // A check that failed before the case gave up counts: a skip never hides it.
        if (ampify::test::Failures() != failuresBefore) {
            std::cerr << "FAILED: " << test.name << '\n';
        } else if (ran) {
            passed++;
        } else {
            skipped++;
        }
    }

    std::ranges::sort(times, std::greater<>{});
    for (size_t i = 0; i < std::min(options->slowest, times.size()); i++) {
        std::cout << std::fixed << std::setprecision(3) << times[i].first << " s  " << times[i].second << '\n';
    }
    std::cout << passed << " / " << selected.size() << " tests passed";
    if (skipped > 0) std::cout << ", " << skipped << " skipped";
    std::cout << '\n';
    return ampify::test::Failures() == 0 ? 0 : 1;
}
