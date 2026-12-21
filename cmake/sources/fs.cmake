# Module fs: Ampify.fs.writeText, text files in <Ampify folder>\output\<id>\ only (src/core/kit/output_files.*), permission fs.output.
list(APPEND AMPIFY_CORE_SOURCES src/core/kit/output_files.cpp src/core/prelude/fs.cpp src/core/natives/fs.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/extensions/fs_tests.cpp)
