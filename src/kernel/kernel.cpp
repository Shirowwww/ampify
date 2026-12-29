// The kernel: a DLL that ampify_launcher.exe loads into AppleMusic.exe and AMPLibraryAgent.exe.
// DllMain only starts a thread. The work happens on that thread, outside the loader lock.

#include <windows.h>
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../core/api/dispatch_names.hpp"
#include "../core/kit/apple_music.hpp"
#include "../core/kit/build_signature.hpp"
#include "../core/extensions/extension.hpp"
#include "../core/extensions/extension_loader.hpp"
#include "../core/base/i18n.hpp"
#include "../core/kit/injection_policy.hpp"
#include "../core/kit/kit_layout.hpp"
#include "../core/player/player_watch.hpp"
#include "../core/base/journal.hpp"
#include "../core/kit/reload.hpp"
#include "../core/kit/safe_mode.hpp"
#include "../core/audio/stereo_outputs.hpp"
#include "../core/base/settings.hpp"
#include "../core/base/shared_file.hpp"
#include "../core/base/text_util.hpp"
#include "../core/ui/ui_model.hpp"
#include "../core/ui_render/apple_tweaks.hpp"
#include "../core/kit/version_gate.hpp"
#include "../core/kit/version_list.hpp"
#include "../win/audio/audio_hooks.hpp"
#include "../win/audio/audio_sharing.hpp"
#include "../win/audio/output_stereo.hpp"
#include "../win/system/kit_watch.hpp"
#include "../win/system/network_fix.hpp"
#include "../win/player/player_buttons.hpp"
#include "../win/system/reliability_watch.hpp"
#include "../win/ui/ui_watchdog.hpp"
#include "../win/system/win_common.hpp"
#include "../win/system/win_host.hpp"

#if defined(AMPIFY_WITH_XAML)
#include "../core/base/json.hpp"
#include "../core/kit/whats_new.hpp"
#include "../win/system/close_to_tray.hpp"
#include "release_facts.hpp"
#include "release_notes.hpp"
#include "../win/theme/theme_service.hpp"
#include "../win/ui/ui_service.hpp"
#include "../win/xaml/xaml_ending.hpp"
#include "../win/xaml/xaml_host.hpp"
#endif

// The Atmos leveler, built into the kernel: the header comes through the include folders of its library target.
#include "atmos-leveler/atmos_windows.hpp"

namespace {

// What breaks Apple Music at load does it in the first seconds (first frame, first theme pass). Twenty seconds counted
// an app closed early twice as two failures, and safe mode left the next start without themes.
constexpr auto kHealthyAfter = std::chrono::seconds(8);
constexpr auto kHealthyRetry = std::chrono::seconds(5);
constexpr auto kReloadEvery = std::chrono::milliseconds(500);
constexpr DWORD kLaterProcessWaitMs = 5000;  // a later AppleMusic.exe that only passes a link is gone by then

// The theme's script follows settings.txt, then the new requests of reload.txt run (src/core/kit/reload.hpp), with the
// settings on disk: `ampify` may have just enabled the element. A missing reload.txt counts as empty: the first text
// is only the baseline, so a file that is created later is not missed. False when a file could not be read for now: the
// requests wait for the next pass.
bool ServiceReloadRequests(const std::filesystem::path& kit, ampify::ReloadWatcher& watcher, ampify::ExtensionLoader& loader,
                           ampify::Settings& settings) {
    const std::filesystem::path file = kit / ampify::kReloadFile;
    const std::optional<std::string> text = ampify::ReadWholeFile(file);
    if (!text && !ampify::IsMissing(file)) return false;  // taken for empty, its requests would all run again
    ampify::Settings now;
    if (!now.Load(kit / ampify::kSettingsFile)) return false;
    ampify::win::audio_hooks::SetStereoOutputs(ampify::audio::StereoOutputs(now));

    std::vector<ampify::ReloadRequest> requests = watcher.Requests(text.value_or(""));
    loader.FollowTheme(settings, now);
    if (requests.empty()) return true;

    settings = now;
    loader.Apply(requests, settings);
    return true;
}

HINSTANCE g_module = nullptr;  // passed to the interface-thread facade

#if defined(AMPIFY_WITH_XAML)
// Records the release run before this one (state.txt) and, at the first start after an update, opens the panel of the
// changes since then once, or the choice of a look at the first start of all; the interface shows it as soon as the
// window is there (core/kit/whats_new.hpp).
void NoteRelease(ampify::Journal& journal, const std::filesystem::path& kit, ampify::UiModel& model) {
    bool due = false;
    bool welcome = false;
    ampify::Settings settings;
    const bool known = settings.Load(kit / ampify::kSettingsFile);
    std::string previous, error;
    bool written = ampify::Settings::UpdateFile(kit / ampify::kStateFile, [&](ampify::Settings& state) {
        ampify::NoteReleaseStart(state, ampify::kKitVersion);
        previous = state.GetString(ampify::kPreviousVersionKey, "");
        due = ampify::ReleaseNotesDue(state, ampify::kKitVersion) && !ampify::kReleaseNotes.empty();
        if (due) state.Set(ampify::kNotesShownKey, std::string(ampify::kKitVersion));
        welcome = known && ampify::WelcomeDue(state, settings);
        if (welcome) state.Set(ampify::kWelcomeShownKey, "1");
    }, error);
    if (!written) {
        journal.Write("What's new: state.txt not written, " + error);  // tried again at the next start
        return;
    }
    if (due && ampify::OpenReleaseNotes(model, ampify::kKitVersion, ampify::NotesSince(ampify::kReleaseNotes, previous))) {
        journal.Write("What's new: the changes from Ampify " + previous + " to " + std::string(ampify::kKitVersion) +
                      " shown after the update");
    }
    if (welcome) {
        ampify::OpenWelcome(model);
        journal.Write("Welcome: the choice of a look shown at the first start");
    }
}
#endif

// Themes and the native interface only touch the interface, so only AppleMusic.exe starts them. Both reach the
// interface thread through the DispatcherQueue of Apple Music's main window (src/win/xaml/xaml_host.hpp). The clicks and
// changes of the rendered trees go back to the JavaScript thread through the elements' queues.
void StartInterface(ampify::Journal& journal, [[maybe_unused]] const std::filesystem::path& kit,
                    [[maybe_unused]] ampify::UiModel& model, [[maybe_unused]] ampify::ExtensionLoader& loader) {
#if defined(AMPIFY_WITH_XAML)
    ampify::win::InstallXamlUiThread(journal);
    // Never destroyed, like the interface service below: its theme session holds XAML objects (resource dictionary,
    // brushes, templates), and a static destructor would release them while Apple Music exits, after XAML is gone.
    static auto* themes = new ampify::win::ThemeService(journal, kit);
    themes->Start(g_module);

    NoteRelease(journal, kit, model);
    // Never destroyed: it holds XAML objects that may only be released on the interface thread.
    static auto* ui = new ampify::win::UiService(journal, kit, model, [target = &loader, notes = &model](const ampify::win::UiEvent& event) {
        if (ampify::TakeOwnPanelEvent(*notes, event.elementId, event.entry)) return;
        if (!event.entry.empty()) {
            target->DeliverEventTo(event.elementId, event.entry, event.valueJson);
            return;
        }
        if (event.click) {
            target->DeliverClickTo(event.elementId, event.callbackId);
            return;
        }
        ampify::Json payload(ampify::Json::Object{});
        payload.Set("id", ampify::Json(static_cast<double>(event.callbackId)));
        std::optional<ampify::Json> value = ampify::Json::Parse(event.valueJson);
        payload.Set("value", value ? *value : ampify::Json());
        target->DeliverEventTo(event.elementId, ampify::dispatch::kChange, payload.Dump());
    });
    ui->Start();
#else
    journal.Write("Themes and native interface: this build has no XAML binding (AMPIFY_XAML), nothing is shown");
#endif
}

// Log, extension host and safe-mode state stay alive until the process exits, so nothing is torn down while the app
// still runs.
DWORD WINAPI KernelMain(LPVOID) {
    ampify::ProcessRole role = ampify::RoleOfImageName(ampify::PathToUtf8(ampify::win::ExecutablePath()));
    if (role == ampify::ProcessRole::Unknown) return 0;
    bool apple = role == ampify::ProcessRole::AppleMusic;
    std::filesystem::path logPath = ampify::win::JournalFile(apple ? "AppleMusic.log" : "AMPLibraryAgent.log");
    // Another Ampify kernel, from another folder, already runs here: a second one would hook the audio and the
    // interface again. It leaves one line in the log, which the first kernel has opened.
    if (!ampify::win::ClaimKernelOfProcess(GetCurrentProcessId())) {
        wchar_t self[MAX_PATH] = {};
        GetModuleFileNameW(g_module, self, MAX_PATH);
        std::ofstream log(logPath, std::ios::app);
        ampify::Journal(log)
            .Write("Another Ampify kernel already runs in this process: this one (" + ampify::win::ToUtf8(self) +
                   ") stays idle");
        return 0;
    }

    // The first process of a role starts its log afresh. A later one, such as the short AppleMusic.exe Windows starts
    // to pass on a music:// link, adds to it instead: the mutex, never closed, marks the log as taken until the first
    // process exits. Both append, so neither writes over the other's lines.
    HANDLE logTaken = CreateMutexW(nullptr, FALSE, apple ? L"Local\\Ampify.AppleMusic.log" : L"Local\\Ampify.AMPLibraryAgent.log");
    bool laterProcess = logTaken && GetLastError() == ERROR_ALREADY_EXISTS;
    if (!laterProcess) std::ofstream(logPath, std::ios::trunc).close();
    static std::ofstream file(logPath, std::ios::app);
    static ampify::Journal journal(file);

    journal.Write("Kernel loaded in " + ampify::PathToUtf8(ampify::win::ExecutablePath().filename()) + " (process " +
                  std::to_string(GetCurrentProcessId()) + ")");
#if defined(AMPIFY_WITH_XAML)
    // Apple Music started again while its window hides in the notification area: Apple would leave it hidden.
    if (apple && laterProcess && ampify::win::WakeHiddenWindow()) {
        journal.Write("Close to tray: asked the running Apple Music to show its window if it hides");
    }
#endif
    // A later AppleMusic.exe is nearly always the short one that passes a link or a new start to the running app and
    // exits within a second: it started every element (a launch counted twice, the Marketplace read again). It waits
    // first; a real Apple Music, started while the previous one was still closing, gets its elements a little late.
    if (apple && laterProcess) Sleep(kLaterProcessWaitMs);

    // Read on every start: the package may have been updated since the launcher last looked.
    std::string version = ampify::AppleMusicVersion(ampify::win::PackageFullName());
    ampify::BuildSignature signature = ampify::CheckBuildSignature(
        ampify::win::ReadFileBytes(ampify::win::ExecutablePath().parent_path() / std::string(ampify::kPlayerDllName)));
    journal.Write(ampify::DescribeSignature(signature));
    // Builds tested after this build of Ampify was compiled, from `ampify versions update` (<data folder>\versions.txt).
    // The signature check above still applies, and an unknown build still leaves the kernel idle.
    std::vector<std::string> extraVersions =
        ampify::LoadVersionList(ampify::win::KitDirectory() / std::string(ampify::kVersionListFile));
    ampify::PolicyVerdict verdict = ampify::DecideKernel(role, version, signature, ampify::KnownAppVersionsWith(extraVersions));
    journal.Write(verdict.reason);
    if (!verdict.allowed) return 0;

    std::filesystem::path kit = ampify::win::KitDirectory();
    static ampify::Settings settings;
    settings.Load(kit / ampify::kSettingsFile);
    // Before anything connects: the songs stuck at 0:00 where a server's IPv6 does not answer, the proxy detection
    // that waits for the network, and the timing of both for the freeze log.
    ampify::uirender::AppleTweaks tweaks = ampify::uirender::ReadAppleTweaks(settings);
    ampify::win::InstallNetworkFixes(journal, {tweaks.ipv4First, tweaks.proxyNoAutodetect, tweaks.freezeLog});

    // Both processes load the JavaScript elements: an element tells them apart with Ampify.process.
    static ampify::WinHost winHost(role == ampify::ProcessRole::AppleMusic ? "ui" : "engine", kit, settings, journal);
    ampify::i18n::SetLanguage(ampify::i18n::LanguageCode(winHost.Locale()));
    static ampify::ExtensionHost host(journal);
    static ampify::ExtensionLoader loader(host, winHost, journal, kit / "extensions");
    loader.SetAppRoot(kit / "apps");
    loader.SetThemeRoot(kit / "themes");
    winHost.SetEventSink([](const std::string& entry, const std::string& payload) { loader.DeliverEvent(entry, payload); });
    ampify::LoadReport report = loader.Discover();
    journal.Write("JavaScript elements accepted: " + std::to_string(report.loaded.size()) + ", rejected: " +
                  std::to_string(report.rejected.size()));

    // The audio platform and the Atmos leveler live where the audio is rendered: AMPLibraryAgent.exe only.
    if (role == ampify::ProcessRole::LibraryAgent) {
        ampify::win::InstallPlayerVolume(&ampify::win::audio_hooks::SetPlayerVolume);  // Ampify.player.setVolume
        host.Add(atmos::hooks::MakeAtmosLevelerExtension(journal, settings));
        ampify::win::audio_hooks::SetStereoOutputs(ampify::audio::StereoOutputs(settings));
        ampify::win::StartAudioSharing(ampify::audio::ProcessAudio(), journal,  // the sound, for the interface
                                       [] { return ampify::win::audio_hooks::StartSoundHooks(journal); });
    }

    // JavaScript runs on this one thread only: QuickJS is not thread-safe, and the shortcuts are delivered to the
    // thread that registered them. Starting the elements here keeps that true.
    // Only the process with an interface draws from the now-playing feed (the karaoke, the play bar's links).
    std::thread([kit, feedsInterface = role == ampify::ProcessRole::AppleMusic] {
        host.StartAll(settings);
        journal.Write("Extension host ready");
        ampify::PlayerWatcher playerWatcher;
        int ticks = 0;
        ampify::ReloadWatcher reload;
        ampify::win::KitWatch kitFiles(kit);  // reload.txt is read again only once something at the kit's root moved
        auto nextReload = std::chrono::steady_clock::now();
        bool reloadDue = false;
        while (true) {
            winHost.Service([](const std::string& elementId, const std::string& combo) {
                loader.DeliverKey(elementId, combo);
            });
            loader.Pump();
            // Changes of the player go to the elements that subscribed to them.
            if (++ticks % ampify::kTicksPerPlayerRead == 0) {
                ampify::PlayerSnapshot snapshot = winHost.Player();
                if (feedsInterface) winHost.PublishNowPlaying(snapshot);
                int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch())
                                    .count();
                for (const std::string& event : playerWatcher.Poll(snapshot, nowMs)) {
                    loader.DeliverPlayer(event, snapshot);
                }
                if (playerWatcher.Progressed()) loader.DeliverPlayer("progress", snapshot);
            }
            if (std::chrono::steady_clock::now() >= nextReload) {
                reloadDue = kitFiles.Moved() || reloadDue;
                if (reloadDue) reloadDue = !ServiceReloadRequests(kit, reload, loader, settings);
                nextReload = std::chrono::steady_clock::now() + kReloadEvery;
            }
            loader.PumpUntil(std::chrono::steady_clock::now() + ampify::kServiceTick);
        }
    }).detach();

#if defined(AMPIFY_WITH_XAML)
    if (role == ampify::ProcessRole::AppleMusic) {
        // Closed by the person before the health check below: the launch did not break the app, since a crash or a
        // hang never ends the interface thread. Two quick closes in a row used to leave the next start without Ampify.
        ampify::win::OnXamlEnding([]() noexcept {
            try {
                ampify::SafeMode safeMode(ampify::win::KitDirectory() / ampify::kStateFile);
                if (safeMode.UnhealthyLaunches() == 0) return;
                journal.Write(std::string("Apple Music closed normally: ") +
                              (safeMode.MarkHealthy() ? "safe mode count reset" : "state.txt not written"));
            } catch (...) {
                // On Apple Music's interface thread as it ends: nothing may escape.
            }
        });
    }
#endif
    if (role == ampify::ProcessRole::AppleMusic) StartInterface(journal, kit, winHost.Ui(), loader);
    if (role == ampify::ProcessRole::AppleMusic && tweaks.freezeLog) ampify::win::StartUiWatchdog(journal);
    if (tweaks.freezeLog && !laterProcess) {
        ampify::win::StartMemoryWatch(journal, ampify::PathToUtf8(ampify::win::ExecutablePath().filename()));
    }
    // Once per start of Apple Music: the short process that passes a link on would only repeat it.
    if (role == ampify::ProcessRole::AppleMusic && !laterProcess) ampify::win::LogKnownConflicts(journal);

    if (role == ampify::ProcessRole::AppleMusic) {
        // The interface process is the one that proves the app is healthy. Its window must not be hung.
        std::this_thread::sleep_for(kHealthyAfter);
        bool warned = false;
        while (!ampify::win::WindowsResponsive(GetCurrentProcessId())) {
            if (!warned) journal.Write("Window not responding after 8 s: retrying every 5 s");
            warned = true;
            std::this_thread::sleep_for(kHealthyRetry);
        }

        ampify::SafeMode safeMode(kit / ampify::kStateFile);
        journal.Write(std::string("Healthy after 8 s: ") +
                      (safeMode.MarkHealthy() ? "safe mode count reset" : "state.txt not written"));
    }
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
        HANDLE thread = CreateThread(nullptr, 0, KernelMain, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
