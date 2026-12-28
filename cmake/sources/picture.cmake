# Module picture: Ampify.picture, an image drawn from a description, copied or saved (src/core/ui/picture.*; drawn with
# Direct2D in src/win/artwork/picture_painter.*). Permissions clipboard.write and fs.output.
list(APPEND AMPIFY_CORE_SOURCES src/core/ui/picture.cpp src/core/prelude/picture.cpp src/core/natives/picture.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/artwork/picture_painter.cpp src/win/system/picture_service.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/ui/picture_tests.cpp)
list(APPEND AMPIFY_TESTS_WIN_SOURCES tests/win/picture_painter_tests.cpp)
