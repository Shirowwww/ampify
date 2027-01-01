#include "open_file.hpp"

#include <windows.h>
#undef GetCurrentTime

#include <shobjidl_core.h>
#include <winrt/base.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../core/base/text_util.hpp"
#include "win_common.hpp"

namespace ampify::win {

namespace {

constexpr auto kLookForStop = std::chrono::milliseconds(200);

HWND AppWindowInFront() {
    HWND front = GetForegroundWindow();
    DWORD process = 0;
    GetWindowThreadProcessId(front, &process);
    return process == GetCurrentProcessId() ? front : nullptr;
}

// Closes the windows of `thread` once nobody waits for the file: the element stopped, and its end waits for this thread.
class ClosesWhenStopped {
public:
    ClosesWhenStopped(DWORD thread, std::function<bool()> stopped)
        : m_watch([thread, stopped = std::move(stopped), this] {
              while (!m_over) {
                  std::this_thread::sleep_for(kLookForStop);
                  if (!stopped || !stopped()) continue;
                  EnumThreadWindows(thread, [](HWND window, LPARAM) { return PostMessageW(window, WM_CLOSE, 0, 0); }, 0);
              }
          }) {}
    ~ClosesWhenStopped() {
        m_over = true;
        m_watch.join();
    }

private:
    std::atomic<bool> m_over = false;
    std::thread m_watch;
};

std::wstring Pattern(const std::vector<std::string>& types) {
    std::wstring pattern;
    for (const std::string& type : types) pattern += (pattern.empty() ? L"*." : L";*.") + FromUtf8(type);
    return pattern;
}

// The path the user picks; empty when they close the window or Windows cannot show it.
std::filesystem::path AskPath(const OpenFileHost::Options& options) {
    const auto dialog = winrt::try_create_instance<IFileOpenDialog>(CLSID_FileOpenDialog);
    if (!dialog) return {};
    const std::wstring pattern = Pattern(options.types);
    const COMDLG_FILTERSPEC filter{pattern.c_str(), pattern.c_str()};
    if (!pattern.empty()) dialog->SetFileTypes(1, &filter);
    FILEOPENDIALOGOPTIONS flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);
    {
        const ClosesWhenStopped watch(GetCurrentThreadId(), options.stopped);
        if (FAILED(dialog->Show(AppWindowInFront()))) return {};
    }
    winrt::com_ptr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.put()))) return {};
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
    const std::filesystem::path picked(path);
    CoTaskMemFree(path);
    return picked;
}

}  // namespace

std::optional<OpenFileHost::File> PickFile(const OpenFileHost::Options& options, std::string* error) {
    static std::atomic<bool> shown = false;
    if (shown.exchange(true)) {
        *error = "a file window is already open";
        return std::nullopt;
    }
    std::filesystem::path path;
    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
        path = AskPath(options);
        CoUninitialize();
    }
    shown = false;
    if (path.empty()) return std::nullopt;
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > kMaxOpenedFileBytes && !ec) {
        *error = "the file is over " + std::to_string(kMaxOpenedFileBytes >> 20) + " MB";
        return std::nullopt;
    }
    std::optional<std::string> bytes = ReadWholeFile(path);
    if (!bytes) {
        *error = "the file could not be read";
        return std::nullopt;
    }
    return OpenFileHost::File{PathToUtf8(path.filename()), *std::move(bytes)};
}

}  // namespace ampify::win
