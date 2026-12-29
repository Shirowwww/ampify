# The easings and the move of the artwork layers serve the module artwork of the Ampify object, so they sit in the core.
list(APPEND AMPIFY_CORE_SOURCES src/core/theme/easing.cpp src/core/theme/artwork_motion.cpp src/core/prelude/artwork.cpp
    src/core/natives/artwork.cpp)

list(APPEND AMPIFY_THEME_SOURCES
    src/core/theme/animation.cpp
    src/core/theme/builtins.cpp
    src/core/theme/color.cpp
    src/core/theme/color_matrix.cpp src/core/theme/dither.cpp src/core/theme/glass_edge.cpp
    src/core/theme/colour_keys.cpp
    src/core/theme/css.cpp
    src/core/theme/css_values.cpp
    src/core/theme/engine.cpp
    src/core/theme/files.cpp
    src/core/theme/fluid_drive.cpp src/core/theme/fluid_look.cpp src/core/theme/fluid_field.cpp
    src/core/theme/glass.cpp
    src/core/theme/glyph_rows.cpp
    src/core/theme/ini.cpp
    src/core/theme/inspector.cpp
    src/core/theme/library.cpp
    src/core/theme/look.cpp
    src/core/theme/first_looks.cpp
    src/core/theme/properties.cpp
    src/core/theme/properties_effects.cpp
    src/core/theme/properties_paint.cpp
    src/core/theme/replay.cpp
    src/core/theme/replay_contrast.cpp
    src/core/theme/retired.cpp
    src/core/theme/rule_index.cpp
    src/core/theme/selector.cpp
    src/core/theme/setting_reach.cpp
    src/core/theme/session.cpp
    src/core/theme/tree_part.cpp
    src/core/theme/theme.cpp
    src/core/theme/theme_colours.cpp
    src/core/theme/theme_derived.cpp
    src/core/theme/theme_settings.cpp
    src/core/theme/value_codec.cpp
    src/core/theme/accent.cpp
    src/core/theme/fonts.cpp
    src/core/theme/hover.cpp
    src/core/theme/layout.cpp
    src/core/theme/pane.cpp
    src/core/theme/report.cpp
    src/core/theme/scheme_choice.cpp
    src/core/theme/snippets.cpp
    src/core/theme/spicetify.cpp
    src/core/theme/worker.cpp)

list(APPEND AMPIFY_TESTS_SOURCES tests/theme/animation_tests.cpp tests/theme/artwork_motion_tests.cpp tests/theme/glyph_rows_tests.cpp tests/theme/blur_band_tests.cpp tests/theme/fluid_tests.cpp tests/theme/look_tests.cpp)

