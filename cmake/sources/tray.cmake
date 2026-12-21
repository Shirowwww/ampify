# Module tray: Ampify.tray, items in Ampify's notification area icon (src/win/system/tray.*). The Windows services that offer the
# Ampify capabilities (src/win/system/win_services.*) and their Windows tests are listed here too.
list(APPEND AMPIFY_CORE_SOURCES src/core/prelude/tray.cpp src/core/natives/tray.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/tray.cpp src/win/system/win_services.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/extensions/tray_tests.cpp)
list(APPEND AMPIFY_TESTS_WIN_SOURCES tests/win/win_services_tests.cpp)
