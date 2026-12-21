# Module discord: Ampify.discord (Rich Presence). Portable framing in src/core/integrations/discord_frame.*, the pipe client in
# src/win/system/discord_ipc.*.
list(APPEND AMPIFY_CORE_SOURCES src/core/integrations/discord_frame.cpp src/core/prelude/discord.cpp src/core/natives/discord.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/discord_ipc.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/integrations/discord_tests.cpp)
