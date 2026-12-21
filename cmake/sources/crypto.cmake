# Module crypto: Ampify.crypto.md5 (src/core/base/md5.*), and the POST side of Ampify.http whose tests share the file.
# Base64 (src/core/base/base64.*) and form bodies (src/core/base/form_data.*) serve Ampify.http.postForm and Ampify.player.artwork.
list(APPEND AMPIFY_CORE_SOURCES src/core/base/md5.cpp src/core/base/base64.cpp src/core/base/form_data.cpp src/core/prelude/crypto.cpp src/core/natives/crypto.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/base/crypto_http_tests.cpp tests/base/http_async_tests.cpp tests/base/form_data_tests.cpp)
