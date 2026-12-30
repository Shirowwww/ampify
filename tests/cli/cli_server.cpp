#include "cli_server.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "../../src/cli/commands.hpp"
#include "../../src/core/base/json.hpp"
#include "../../src/core/base/text_util.hpp"
#ifdef _WIN32
#include "../../src/win/system/win_common.hpp"
#endif

namespace ampify::test {

namespace {

#ifdef _WIN32
using win::FromUtf8;
using win::ToUtf8;
#endif

// The answers' own way out: what a command starts (tar, node) inherits the standard output, and must not write there.
std::FILE* TakeStandardOutput() {
#ifdef _WIN32
    std::FILE* answers = _fdopen(_dup(1), "wb");
    const int nowhere = _open("NUL", _O_RDWR);
    _dup2(nowhere, 1);
    _dup2(nowhere, 2);
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(nowhere));
    for (DWORD standard : {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) SetStdHandle(standard, handle);
#else
    std::FILE* answers = fdopen(dup(1), "wb");
    const int nowhere = open("/dev/null", O_RDWR);
    dup2(nowhere, 1);
    dup2(nowhere, 2);
#endif
    return answers;
}

std::string TextOf(const Json& request, const char* name) {
    const Json* value = request.Find(name);
    return value && value->AsString() ? *value->AsString() : std::string();
}

// Empty when it is not set, as Windows sees it.
std::string Variable(const std::string& name) {
#ifdef _WIN32
    const wchar_t* value = _wgetenv(FromUtf8(name).c_str());
    return value ? ToUtf8(value) : std::string();
#else
    const char* value = std::getenv(name.c_str());
    return value ? value : std::string();
#endif
}

void SetVariable(const std::string& name, const std::string& value) {
#ifdef _WIN32
    _wputenv_s(FromUtf8(name).c_str(), FromUtf8(value).c_str());
#else
    setenv(name.c_str(), value.c_str(), 1);
#endif
}

// The environment one request asks for; the variables get their values back after it.
class Environment {
public:
    explicit Environment(const Json* asked) {
        if (!asked || !asked->AsObject()) return;
        for (const auto& [name, value] : *asked->AsObject()) {
            m_before.emplace_back(name, Variable(name));
            SetVariable(name, value.AsString() ? *value.AsString() : std::string());
        }
    }
    ~Environment() {
        for (const auto& [name, value] : m_before) SetVariable(name, value);
    }
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;

private:
    std::vector<std::pair<std::string, std::string>> m_before;
};

}  // namespace

int ServeCli() {
    std::FILE* answers = TakeStandardOutput();
    const std::filesystem::path home = std::filesystem::current_path();
    std::string line;
    while (std::getline(std::cin, line)) {
        const std::optional<Json> request = Json::Parse(line);
        const Json* listed = request ? request->Find("arguments") : nullptr;
        if (!listed || !listed->AsArray()) return 2;
        std::vector<std::string> arguments;
        for (const Json& argument : *listed->AsArray()) arguments.push_back(argument.AsString() ? *argument.AsString() : "");

        std::istringstream in(TextOf(*request, "input"));
        std::ostringstream out;
        std::ostringstream err;
        std::filesystem::current_path(Utf8ToPath(TextOf(*request, "folder")));
        const int code = [&] {
            const Environment environment(request->Find("environment"));
            return cli::Run(arguments, in, out, err);
        }();
        std::filesystem::current_path(home);  // the test deletes its folder, which a current folder would hold

        Json answer(Json::Object{});
        answer.Set("code", Json(static_cast<double>(code)));
        answer.Set("out", Json(out.str()));
        answer.Set("err", Json(err.str()));
        const std::string text = answer.Dump() + "\n";
        std::fwrite(text.data(), 1, text.size(), answers);
        std::fflush(answers);
    }
    return 0;
}

}  // namespace ampify::test
