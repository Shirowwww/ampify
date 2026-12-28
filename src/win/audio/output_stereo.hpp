#pragma once

// Dolby Atmos songs in stereo on the outputs chosen in the settings (src/core/audio/stereo_outputs.hpp).

#include <set>
#include <string>
#include <vector>

namespace ampify::win::audio_hooks {

struct AudioOutput {
    std::string key;   // audio::OutputKey
    std::string name;  // as Windows shows it: "Speakers (Realtek(R) Audio)"
};

// The outputs plugged in and switched on, for the settings page. Empty when Windows gives none.
std::vector<AudioOutput> AudioOutputs();

// The outputs set to stereo, from settings.txt. Any thread.
void SetStereoOutputs(std::set<std::string> outputs);

// Called every 100 ms or so in AMPLibraryAgent.exe, from one thread: looks at Windows' output once a second and asks
// Apple's player for the songs' stereo versions while it is one of those. True while it is.
bool FollowOutput();

}  // namespace ampify::win::audio_hooks
