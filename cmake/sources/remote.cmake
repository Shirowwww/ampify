# Module remote: Ampify.remote and the local remote control. Portable HTTP parser and security rules in
# src/core/integrations/remote_http.*, the routes in src/core/integrations/remote_protocol.*, the 127.0.0.1 server in src/win/system/remote_server.*.
list(APPEND AMPIFY_CORE_SOURCES src/core/integrations/remote_http.cpp src/core/integrations/remote_protocol.cpp src/core/prelude/remote.cpp src/core/natives/remote.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/remote_server.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/integrations/remote_tests.cpp)
