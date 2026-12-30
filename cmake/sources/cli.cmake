list(APPEND AMPIFY_CLI_PORTABLE_SOURCES
    src/cli/sha256.cpp
    src/cli/sing.cpp
    src/cli/zip_piece.cpp
    src/cli/element.cpp
    src/cli/catalog.cpp
    src/cli/catalog_stats.cpp
    src/cli/own_updates.cpp
    src/cli/kit.cpp
    src/cli/backup.cpp
    src/cli/kit_swap.cpp
    src/cli/archive.cpp
    src/cli/watch.cpp
    src/cli/release.cpp
    src/cli/zip_writer.cpp
    src/cli/zip_reader.cpp
    src/cli/anonymize.cpp
    src/cli/compile.cpp
    src/cli/theme_commands.cpp
    src/cli/theme_replay.cpp
    src/cli/theme_diff.cpp
    src/cli/replay_command.cpp
    src/cli/replay_wireframe.cpp
    src/cli/dump_scrub.cpp)

# All of ampify but its main(): the tests run the commands without starting the program.
list(APPEND AMPIFY_CLI_SOURCES
    src/cli/commands.cpp
    src/cli/marketplace.cpp
    src/cli/activation.cpp
    src/cli/author.cpp
    src/cli/publish.cpp
    src/cli/sdk_types.cpp
    src/cli/develop.cpp
    src/cli/platform.cpp
    src/cli/diagnose.cpp
    src/cli/report.cpp
    src/cli/transfer.cpp
    src/cli/test_runner.cpp
    src/cli/theme_import.cpp
    src/cli/maintenance.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    list(APPEND AMPIFY_CLI_SOURCES src/cli/platform_win.cpp src/cli/report_win.cpp)
else()
    list(APPEND AMPIFY_CLI_SOURCES src/cli/platform_posix.cpp)
endif()
