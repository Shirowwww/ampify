# Module midi: Ampify.midi. Portable decoding and bindings in src/core/integrations/midi_map.*, the winmm input in src/win/system/midi.*.
list(APPEND AMPIFY_CORE_SOURCES src/core/integrations/midi_map.cpp src/core/prelude/midi.cpp src/core/natives/midi.cpp)
list(APPEND AMPIFY_WIN_SOURCES src/win/system/midi.cpp)
list(APPEND AMPIFY_TESTS_SOURCES tests/integrations/midi_tests.cpp)
