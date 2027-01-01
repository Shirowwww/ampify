# Module library: Ampify.library.tracks, the tracks and play counts of Apple Music's library file
# (src/core/library/musicdb.*, with its zlib decoder src/core/library/inflate.*), permission library.read, and the
# tracks of one album with Apple's ids for them (src/core/library/album_tracks.*, apple.albumClick).
list(APPEND AMPIFY_CORE_SOURCES src/core/library/inflate.cpp src/core/library/musicdb.cpp
     src/core/library/album_tracks.cpp src/core/prelude/library.cpp src/core/natives/library.cpp)
# Module playlists: Ampify.playlists, through the commands of Apple's engine (src/core/library/playlist_commands.*).
list(APPEND AMPIFY_CORE_SOURCES src/core/library/playlist_commands.cpp src/core/library/playlist_writer.cpp
     src/core/prelude/playlists.cpp src/core/natives/playlists.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/library/playlist_tests.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/library/library_tests.cpp tests/library/album_tracks_tests.cpp)
# The covers of the library's songs (Ampify.library.artwork), through the SQLite of Windows.
list(APPEND AMPIFY_WIN_SOURCES src/win/system/library_artwork.cpp)
list(APPEND AMPIFY_TESTS_WIN_SOURCES tests/win/library_artwork_tests.cpp)
