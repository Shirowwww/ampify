#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../core/base/journal.hpp"
#include "../../core/natives/spotify.hpp"

namespace ampify::win {

// Ampify.spotify on Windows: runs spotify_cli.exe, which comes with the Spotify app, and holds Spotify silent in the volume
// mixer. One thread does both, one command after the other, and only exists once an element has asked for something.
//
// While Spotify is silenced, a second program waits for this one to end (`ampify spotify-guard`): however Apple Music goes,
// Spotify does not play on unheard.
class SpotifyControl final : public SpotifyHost {
public:
    explicit SpotifyControl(Journal& journal);
    ~SpotifyControl() override;

    void RunSpotify(const std::string& owner, std::vector<std::string> arguments, Done done) override;
    void MuteSpotify(const std::string& owner, bool muted, Done done) override;
    void Forget(const std::string& owner) override;

private:
    struct Caller {
        std::string owner;
        std::uint64_t generation = 0;
        Done done;
    };
    struct Command {
        std::vector<std::string> arguments;
        Caller caller;
    };
    struct Wanted {
        bool muted = false;
        Caller caller;
    };

    Caller CallerOf(const std::string& owner, Done done);  // under m_lock
    void Wake();                                            // under m_lock
    void Loop();
    void Report(const Caller& caller, int code, const std::string& out);
    void HoldSound();
    void LetGo();
    void StartGuard();
    void StopGuard();

    Journal& m_journal;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::thread m_thread;
    std::atomic<bool> m_ending{false};
    std::deque<Command> m_commands;
    std::map<std::string, std::uint64_t> m_generation;
    std::optional<Wanted> m_wanted;   // what the sound of Spotify has to be, until it is heard again
    bool m_told = false;              // the one who asked knows
    bool m_letGo = false;             // the element that silenced it is gone
    std::chrono::steady_clock::time_point m_soonUntil;  // Spotify may start a sound until then: looked at often
    void* m_guard = nullptr;          // a HANDLE, the thread's own

    std::mutex m_reporting;           // held while a `done` runs, so Forget waits for it
};

// `ampify spotify-guard <process>`: waits for that process to end, then pauses a Spotify it left silent and lets it be heard.
void GuardSpotify(unsigned long process);

}  // namespace ampify::win
