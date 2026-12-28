# Module player on Windows: Apple's player (AMP.Services.Player), the Windows media controls (SMTC) and the media
# keys behind Ampify.player, plus the queue capability (src/core/player/player_queue.hpp). The portable mapping and command routing
# are in src/core/player/player_model.*, tested on Linux; the WinRT calls are in win/, tested on Windows with fake objects.
list(APPEND AMPIFY_CORE_SOURCES src/core/player/player_model.cpp src/core/player/apple_web.cpp src/core/player/catalog_reading.cpp src/core/player/song_twin.cpp src/core/player/catalog_find.cpp src/core/player/song_beats.cpp src/core/player/beat_reading.cpp src/core/player/player_queue.cpp src/core/player/engine_queue.cpp src/core/player/lyrics.cpp src/core/ui/lyrics_fill.cpp src/core/ui/lyrics_emphasis.cpp src/core/ui/lyrics_words.cpp src/core/ui/lyrics_sharp.cpp src/core/player/now_playing.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/xaml/winrt_abi.cpp src/win/player/amp_player.cpp src/win/player/amp_item.cpp src/win/player/smtc_session.cpp src/win/player/player_bridge.cpp src/win/player/beat_source.cpp src/win/player/agent_commands.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/player/player_model_tests.cpp tests/player/apple_web_tests.cpp tests/player/song_twin_tests.cpp tests/player/catalog_find_tests.cpp tests/player/engine_queue_tests.cpp tests/player/song_beat_tests.cpp tests/player/lyrics_tests.cpp tests/ui/lyrics_fill_tests.cpp tests/ui/lyrics_emphasis_tests.cpp tests/ui/lyrics_words_tests.cpp tests/ui/lyrics_sharp_tests.cpp tests/player/player_modes_tests.cpp
    tests/player/player_extras_tests.cpp)
list(APPEND AMPIFY_TESTS_WIN_SOURCES tests/win/amp_player_tests.cpp)
list(APPEND AMPIFY_TESTS_WIN_SOURCES tests/win/smtc_session_tests.cpp)
