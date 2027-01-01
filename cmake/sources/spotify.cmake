# Module spotify: Ampify.spotify, the Spotify app of this PC. Its command line is run by src/win/system/spotify_control.*, its
# sound in the volume mixer is switched by src/win/audio/app_mute.*.
list(APPEND AMPIFY_CORE_SOURCES src/core/prelude/spotify.cpp src/core/natives/spotify.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/spotify_control.cpp src/win/audio/app_mute.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/integrations/spotify_tests.cpp)
