# Audio for the elements: analysis (levels, spectrum, tempo), equalizer, the AudioHost capability and its engine, the
# portable sample path the Windows audio hooks run (gain ramp, spatial object pass, K-weighting, live loudness), the
# bars of `content: bars(n)`, the beat of `animation: ... on-beat`, the beats of a song and their offset, colour extraction, and the modules audioAnalysis,
# audioSing and color of the Ampify object.
list(APPEND AMPIFY_CORE_SOURCES
    src/core/audio/analysis.cpp
    src/core/audio/equalizer.cpp
    src/core/audio/audio_engine.cpp
    src/core/audio/audio_share.cpp
    src/core/audio/bar_meter.cpp
    src/core/audio/bar_shapes.cpp
    src/core/audio/bass_hits.cpp
    src/core/audio/beat_grid.cpp
    src/core/audio/beat_pulse.cpp
    src/core/audio/front_pair.cpp
    src/core/audio/gain_ramp.cpp
    src/core/audio/k_weighting.cpp
    src/core/audio/live_loudness.cpp
    src/core/audio/stereo_outputs.cpp
    src/core/audio/object_pass.cpp
    src/core/audio/sample_path.cpp
    src/core/audio/stream_speed.cpp
    src/core/ui/color_extract.cpp
    src/core/prelude/audio_analysis.cpp
    src/core/prelude/audio_sing.cpp
    src/core/prelude/color.cpp
    src/core/prelude/music.cpp
    src/core/natives/audio_analysis.cpp
    src/core/natives/sing.cpp
    src/core/natives/color.cpp
    src/core/natives/music.cpp)

list(APPEND AMPIFY_TESTS_SOURCES
    tests/audio/audio_tests.cpp
    tests/audio/audio_module_tests.cpp
    tests/audio/beat_grid_tests.cpp
    tests/audio/front_pair_tests.cpp
    tests/audio/stream_speed_tests.cpp)
