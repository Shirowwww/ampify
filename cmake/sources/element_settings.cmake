# The settings card of an element as portable logic: groups, search, reset values, and the settings file that shares
# one element's setup (src/core/extensions/element_settings.cpp) and its tests.
list(APPEND AMPIFY_CORE_SOURCES src/core/extensions/element_settings.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/extensions/element_settings_tests.cpp tests/extensions/manifest_settings_tests.cpp)
