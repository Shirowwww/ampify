#pragma once

#include <string_view>

namespace ampify::win {

// The sounds of one program in the volume mixer of Windows, on every output. The calling thread has COM.
struct AppSounds {
    int count = 0;  // how many there are
    int muted = 0;  // how many were silenced before the call
};

AppSounds ReadAppSounds(std::wstring_view program);               // "Spotify.exe"
AppSounds SetAppMuted(std::wstring_view program, bool muted);

}  // namespace ampify::win
