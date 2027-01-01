# Module fs: Ampify.fs.writeText, text files in <Ampify folder>\output\<id>\ only (src/core/kit/output_files.*), permission fs.output; Ampify.fs.openText, the file the user picks
# (src/win/system/open_file.*), permission fs.open.
list(APPEND AMPIFY_CORE_SOURCES src/core/kit/output_files.cpp src/core/prelude/fs.cpp src/core/natives/fs.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/open_file.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/extensions/fs_tests.cpp)
