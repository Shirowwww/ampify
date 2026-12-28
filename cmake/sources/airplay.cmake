# Module airplay: Ampify.airplay, a remote for HomePods and Apple TVs (AirPlay 2 with MRP inside, after pyatv). The
# protocol, portable and driven by bytes, in src/core/airplay/; discovery and sockets in src/win/system/airplay_service.*.
list(APPEND AMPIFY_CORE_SOURCES src/core/airplay/crypto.cpp src/core/airplay/srp.cpp src/core/airplay/hap.cpp
    src/core/airplay/plist.cpp src/core/airplay/rtsp.cpp src/core/airplay/mrp.cpp src/core/airplay/pairing.cpp
    src/core/airplay/pairing_store.cpp
    src/core/airplay/session.cpp src/core/airplay/device.cpp src/core/prelude/airplay.cpp src/core/natives/airplay.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/airplay_service.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/airplay/airplay_tests.cpp tests/airplay/airplay_session_tests.cpp
    tests/airplay/pairing_store_tests.cpp)
