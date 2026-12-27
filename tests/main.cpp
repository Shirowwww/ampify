#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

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

}  // namespace

int main() {
    const OwnTemporaryFolder own;
    int passed = 0;
    int skipped = 0;
    for (const ampify::test::Case& test : ampify::test::Cases()) {
        int failuresBefore = ampify::test::Failures();
        try {
            test.run();
        } catch (const ampify::test::StopCase&) {
            // REQUIRE already reported the failure
        } catch (const ampify::test::SkipCase& skip) {
            std::cerr << "SKIPPED: " << test.name << ": " << skip.reason << '\n';
            skipped++;
            continue;
        } catch (const std::exception& error) {
            ampify::test::ReportFailure(test.name.c_str(), 0, std::string("exception: ") + error.what());
        } catch (...) {
            ampify::test::ReportFailure(test.name.c_str(), 0, "unknown exception");
        }

        if (ampify::test::Failures() == failuresBefore) {
            passed++;
        } else {
            std::cerr << "FAILED: " << test.name << '\n';
        }
    }

    std::cout << passed << " / " << ampify::test::Cases().size() << " tests passed";
    if (skipped > 0) std::cout << ", " << skipped << " skipped";
    std::cout << '\n';
    return ampify::test::Failures() == 0 ? 0 : 1;
}
