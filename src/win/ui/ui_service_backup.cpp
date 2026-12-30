// Settings > Ampify > Advanced: everything the user has in Ampify saved to one file they choose, and put back from
// one, with Undo. The work is `ampify export`, `ampify import` and `ampify restore`.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/xaml_ending.hpp"

#include "../../core/kit/saved_data.hpp"

#include <shobjidl.h>

#include <ctime>
#include <format>

namespace ampify::win::ui_service_detail {

namespace {

enum class FileChoice { Save, Open };

// "Ampify 2026-12-29.zip", so several backups sort by day.
std::wstring TodaysFileName() {
    const std::time_t now = std::time(nullptr);
    std::tm day{};
    localtime_s(&day, &now);
    wchar_t name[32] = {};
    std::wcsftime(name, std::size(name), L"Ampify %Y-%m-%d.zip", &day);
    return name;
}

winrt::hresult AskForFile(FileChoice choice, HWND owner, const std::wstring& typeName, std::filesystem::path& file) {
    winrt::com_ptr<IFileDialog> dialog;
    const CLSID kind = choice == FileChoice::Save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
    HRESULT result = CoCreateInstance(kind, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()));
    if (FAILED(result)) return result;
    const COMDLG_FILTERSPEC types[] = {{typeName.c_str(), L"*.zip"}};
    dialog->SetFileTypes(1, types);
    dialog->SetDefaultExtension(L"zip");
    if (choice == FileChoice::Save) dialog->SetFileName(TodaysFileName().c_str());
    FILEOPENDIALOGOPTIONS options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) dialog->SetOptions(options | FOS_FORCEFILESYSTEM);
    result = dialog->Show(owner);
    if (FAILED(result)) return result;  // closed without a choice, too
    winrt::com_ptr<IShellItem> item;
    result = dialog->GetResult(item.put());
    if (FAILED(result)) return result;
    wchar_t* path = nullptr;
    result = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
    if (SUCCEEDED(result)) file = path;
    CoTaskMemFree(path);
    return result;
}

// Windows' file dialog on a thread of its own: opened on the interface thread, its message loop would run Apple
// Music's handlers inside a click. `done` runs there with the file, or an empty path when none was chosen.
void ChooseFile(FileChoice choice, HWND owner, std::function<void(std::filesystem::path)> done, Journal& journal) {
    std::wstring typeName(Wide(i18n::Text("backup.fileType")));
    std::thread([choice, owner, typeName, done = std::move(done), &journal] {
        std::filesystem::path file;
        try {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            const winrt::hresult result = AskForFile(choice, owner, typeName, file);
            if (result < 0 && result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
                journal.Write("Backup: the file dialog did not open (" + std::format("{:#010x}", static_cast<unsigned>(result)) + ")");
            }
            if (SUCCEEDED(com)) CoUninitialize();
            done(std::move(file));
        } catch (...) {
            // Nothing may escape a detached thread.
        }
    }).detach();
}

// The name of the backup made before an import or a restore, as `ampify` prints it (kBackedUpAs).
std::string BackupNameIn(const std::string& output) {
    const std::size_t start = output.find(kBackedUpAs);
    if (start == std::string::npos) return {};
    const std::size_t from = start + kBackedUpAs.size();
    return output.substr(from, output.find_first_of(".\r\n", from) - from);
}

void ShowBackup(UiService::Shared& shared) {
    const BackupRow& row = shared.backupRow;
    if (!row.line) return;
    row.save.IsEnabled(!shared.backup.busy);
    row.restore.IsEnabled(!shared.backup.busy);
    row.undo.IsEnabled(!shared.backup.busy);
    row.line.Text(Wide(shared.backup.line));
    row.undo.Visibility(shared.backup.undoName.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    row.result.Visibility(shared.backup.line.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    if (auto peer = automation::Peers::FrameworkElementAutomationPeer::FromElement(row.line)) {
        peer.RaiseAutomationEvent(automation::Peers::AutomationEvents::LiveRegionChanged);
    }
}

// The settings on this page may all have changed: it is built again, on the same tab.
void BuildPageAgain(UiService::Shared& shared) {
    shared.lookChanges = {};  // Undo would bring back values from before
    std::vector<std::shared_ptr<WindowContext>> windows;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        windows = shared.windows;
    }
    for (const std::shared_ptr<WindowContext>& context : windows) {
        if (context->role != WindowRole::Main) continue;
        context->ampifyPageStale = true;
        QueueRefresh(shared.weak_from_this(), context);
    }
}

using BackupDone = std::function<void(UiService::Shared& shared, int code, const std::string& output)>;

// Runs one command with the row's buttons off, then `done` on the interface thread. Called on that thread.
void RunBackupCommand(UiService::Shared& shared, std::vector<std::string> arguments, const char* doingKey, BackupDone done) {
    shared.backup = {i18n::Text(doingKey), {}, true};
    ShowBackup(shared);
    arguments.insert(arguments.end(), {"--yes", "--kit-dir", PathToUtf8(shared.kit)});
    RunAmpifyForOutput(arguments, [weak = shared.weak_from_this(), what = arguments.front(), done = std::move(done),
                                   queue = dispatching::DispatcherQueue::GetForCurrentThread()](int code,
                                                                                               const std::string& output) {
        TryEnqueueUi(queue, [weak, what, done, code, output] {
            SharedPtr live = weak.lock();
            if (!live) return;
            live->journal.Write("Backup: ampify " + what + " from the Ampify page (code " + std::to_string(code) + ")" +
                                (code == 0 ? "" : ": " + output));
            live->backup.busy = false;
            done(*live, code, output);
            ShowBackup(*live);
        });
    });
}

void SaveTo(UiService::Shared& shared, const std::filesystem::path& file) {
    RunBackupCommand(shared, {"export", PathToUtf8(file)}, "backup.saving",
                     [name = PathToUtf8(file)](UiService::Shared& live, int code, const std::string&) {
                         live.backup.line = i18n::Text(code == 0 ? "backup.saved" : "backup.saveFailed", {{"path", name}});
                     });
}

void RestoreFrom(UiService::Shared& shared, const std::filesystem::path& file) {
    RunBackupCommand(shared, {"import", PathToUtf8(file)}, "backup.restoring",
                     [name = PathToUtf8(file.filename())](UiService::Shared& live, int code, const std::string& output) {
                         live.backup.undoName = BackupNameIn(output);
                         const char* stopped = live.backup.undoName.empty() ? "backup.restoreFailed" : "backup.restoreStopped";
                         live.backup.line = i18n::Text(code == 0 ? "backup.restored" : stopped, {{"name", name}});
                         if (code == 0) BuildPageAgain(live);
                     });
}

void UndoRestore(UiService::Shared& shared) {
    const std::string name = shared.backup.undoName;
    if (name.empty()) return;
    RunBackupCommand(shared, {"restore", "--backup", name}, "backup.restoring",
                     [name](UiService::Shared& live, int code, const std::string&) {
                         live.backup.line = i18n::Text(code == 0 ? "backup.undone" : "backup.undoFailed", {{"name", name}});
                         if (code == 0) {
                             BuildPageAgain(live);
                         } else {
                             live.backup.undoName = name;
                         }
                     });
}

// Asks for a file, then runs `act` with it on the interface thread. The buttons are off meanwhile: one dialog at a time.
void AskThen(UiService::Shared& shared, FileChoice choice,
             std::function<void(UiService::Shared& shared, const std::filesystem::path& file)> act) {
    shared.backup.busy = true;
    ShowBackup(shared);
    HWND owner = WindowHandle(AppWindowOf(WindowRole::Main));
    dispatching::DispatcherQueue queue = dispatching::DispatcherQueue::GetForCurrentThread();
    ChooseFile(choice, owner, [weak = shared.weak_from_this(), queue, act = std::move(act)](std::filesystem::path file) {
        TryEnqueueUi(queue, [weak, act, file = std::move(file)] {
            SharedPtr live = weak.lock();
            if (!live) return;
            live->backup.busy = false;
            if (file.empty()) {
                ShowBackup(*live);
            } else {
                act(*live, file);
            }
        });
    }, shared.journal);
}

controls::Button BackupButton(UiService::Shared& shared, const char* textKey, const char* name,
                              void (*action)(UiService::Shared& shared)) {
    controls::Button button;
    if (shared.probe.button) button.Style(shared.probe.button);
    button.Content(winrt::box_value(Wide(i18n::Text(textKey))));
    button.VerticalAlignment(xaml::VerticalAlignment::Center);
    Name(button, name, i18n::Text(textKey));
    button.Click([owner = &shared, action](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            action(*owner);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return button;
}

}  // namespace

void AddBackupRow(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows) {
    BackupRow row;
    row.save = BackupButton(shared, "backup.save", "AMPIFY_BackupSave", [](UiService::Shared& owner) {
        AskThen(owner, FileChoice::Save, SaveTo);
    });
    row.restore = BackupButton(shared, "backup.restore", "AMPIFY_BackupRestore", [](UiService::Shared& owner) {
        AskThen(owner, FileChoice::Open, RestoreFrom);
    });
    row.undo = BackupButton(shared, "look.undo", "AMPIFY_BackupUndo", UndoRestore);
    row.line = MakeText(L"", "caption", true, &shared.probe);
    row.line.TextWrapping(xaml::TextWrapping::Wrap);
    row.line.VerticalAlignment(xaml::VerticalAlignment::Center);
    automation::AutomationProperties::SetLiveSetting(row.line, automation::Peers::AutomationLiveSetting::Polite);

    controls::StackPanel buttons;
    buttons.Orientation(controls::Orientation::Horizontal);
    buttons.Spacing(8);
    buttons.Children().Append(row.save);
    buttons.Children().Append(row.restore);

    // The line takes the room there is and wraps; Undo stays at its right.
    row.result = controls::Grid();
    row.result.ColumnSpacing(16);
    row.result.Margin(xaml::Thickness{0, 8, 0, 0});
    controls::ColumnDefinition text;
    text.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    controls::ColumnDefinition right;
    right.Width(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    row.result.ColumnDefinitions().Append(text);
    row.result.ColumnDefinitions().Append(right);
    controls::Grid::SetColumn(row.undo, 1);
    row.result.Children().Append(row.line);
    row.result.Children().Append(row.undo);

    const std::string label = i18n::Text("backup.title");
    const std::string help = i18n::Text("backup.help");
    controls::StackPanel whole;
    whole.Children().Append(SettingsLabelledRow(shared, label, help, buttons));
    whole.Children().Append(row.result);
    shared.backupRow = row;
    ShowBackup(shared);
    AddSettingsRow(nav, rows, whole, {label, help});
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
