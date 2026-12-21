# Module cache: Ampify.cache, JSON values in their own files under cache\<id>\ of the kit, natives beside storage's
# (src/core/natives/storage.cpp). The portable folder logic is src/core/extensions/file_cache.*.
list(APPEND AMPIFY_CORE_SOURCES src/core/extensions/file_cache.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/extensions/file_cache_tests.cpp)
