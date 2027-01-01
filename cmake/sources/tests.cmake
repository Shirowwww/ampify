# AMPIFY_TESTS_WIN_SOURCES is added when targeting Windows. A package may list its own tests in its own file with
# list(APPEND AMPIFY_TESTS_SOURCES ...).
list(APPEND AMPIFY_TESTS_SOURCES
    tests/main.cpp
    tests/base/core_tests.cpp
    tests/base/settings_catalog_tests.cpp
    tests/kit/release_screen_tests.cpp
    tests/base/shortcut_tests.cpp
    tests/kit/whats_new_tests.cpp
    tests/base/text_util_tests.cpp
    tests/ui/video_rewind_tests.cpp
    tests/ui/video_start_tests.cpp
    tests/audio/atmos_tests.cpp
    tests/kit/apple_music_tests.cpp
    tests/kit/policy_tests.cpp
    tests/cli/cli_server.cpp
    tests/cli/cli_tests.cpp
    tests/base/json_tests.cpp
    tests/extensions/manifest_tests.cpp
    tests/extensions/js_runtime_tests.cpp
    tests/extensions/script_extension_tests.cpp
    tests/extensions/loader_tests.cpp
    tests/audio/pipeline_tests.cpp
    tests/theme/theme_tests.cpp tests/theme/dither_tests.cpp tests/theme/glass_edge_tests.cpp
    tests/theme/replay_tests.cpp
    tests/theme/theme_names_tests.cpp
    tests/theme/replay_report_tests.cpp
    tests/cli/replay_cli_tests.cpp
    tests/theme/replay_contrast_tests.cpp
    tests/theme/replay_removal_tests.cpp
    tests/theme/theme_color_animation_tests.cpp
    tests/extensions/gain_board_tests.cpp
    tests/ui/sidebar_hold_tests.cpp
    tests/ui/song_room_tests.cpp
    tests/player/presence_tests.cpp
    tests/theme/tick_pace_tests.cpp
    tests/theme/width_ease_tests.cpp
    tests/ui/playbar_place_tests.cpp
    tests/theme/rule_index_tests.cpp
    tests/theme/tree_part_tests.cpp
    tests/theme/setting_reach_tests.cpp
    tests/ui/progress_mark_tests.cpp
    tests/ui/hover_readout_tests.cpp
    tests/theme/merged_snippets_tests.cpp
    tests/ui/lyrics_window_tests.cpp
    tests/ui/user_order_tests.cpp
    tests/ui/order_board_tests.cpp
    tests/ui/apple_names_tests.cpp
    tests/ui/page_history_tests.cpp
    tests/ui/panel_background_tests.cpp
    tests/ui/caption_clearance_tests.cpp
    tests/ui/sidebar_groups_tests.cpp
    tests/ui/sidebar_entry_tests.cpp
    tests/ui/topbar_tests.cpp
    tests/ui/artwork_shade_tests.cpp
    tests/theme/value_codec_tests.cpp
    tests/theme/element_table_tests.cpp
    tests/player/player_watch_tests.cpp
    tests/ui/ui_model_tests.cpp
    tests/ui/ui_element_tests.cpp
    tests/theme/theme_script_tests.cpp
    tests/kit/reload_tests.cpp
    tests/kit/signature_tests.cpp
    tests/kit/watch_tests.cpp
    tests/kit/kit_tests.cpp
    tests/extensions/api_module_tests.cpp
    tests/extensions/image_source_tests.cpp
    tests/extensions/api_extras_tests.cpp
    tests/cli/parity_tests.cpp
    tests/ui/ui_watchdog_tests.cpp
    tests/kit/licence_file_tests.cpp
    tests/kit/orphan_agent_tests.cpp
    tests/kit/reliability_tests.cpp
    tests/kit/off_notice_tests.cpp)

list(APPEND AMPIFY_TESTS_WIN_SOURCES tests/win/win_host_tests.cpp tests/win/win_common_tests.cpp tests/win/kernel_claim_tests.cpp
    tests/win/ui_thread_tests.cpp tests/win/hook_lock_tests.cpp tests/win/kit_watch_tests.cpp
    tests/win/kit_command_tests.cpp tests/win/thread_stack_tests.cpp)
