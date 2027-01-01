# Windows only: the shared helpers (ampify_win), the kernel DLL, the XAML backend, the launcher and the installer. The
# lists are always defined; CMakeLists.txt uses them only when targeting Windows.
list(APPEND AMPIFY_WIN_SOURCES src/win/system/win_common.cpp src/win/system/package.cpp src/win/system/win_host.cpp src/win/system/hook.cpp
    src/win/xaml/ui_thread.cpp src/win/system/kit_command.cpp src/win/artwork/wic_image.cpp src/win/artwork/video_loop.cpp src/win/artwork/gif_writer.cpp src/win/artwork/webp_writer.cpp src/win/system/background.cpp
    src/win/system/package_debug.cpp src/win/system/network_fix.cpp src/win/audio/audio_sharing.cpp
    src/win/audio/audio_hooks.cpp src/win/audio/player_volume.cpp src/win/audio/output_stereo.cpp src/win/audio/player_rate.cpp src/win/audio/output_record.cpp
    src/win/ui/ui_watchdog.cpp src/win/system/thread_stack.cpp src/win/system/reliability_watch.cpp src/win/system/kit_watch.cpp)

list(APPEND AMPIFY_KERNEL_SOURCES src/kernel/kernel.cpp)

list(APPEND AMPIFY_XAML_SOURCES src/win/xaml/xaml_backend.cpp src/win/xaml/xaml_snapshot.cpp src/win/xaml/xaml_artwork.cpp src/win/xaml/xaml_decor.cpp src/win/xaml/xaml_reparent.cpp
    src/win/xaml/xaml_resources.cpp src/win/xaml/xaml_properties.cpp src/win/xaml/xaml_read.cpp src/win/xaml/xaml_motion.cpp src/win/xaml/xaml_states.cpp src/win/theme/mini_player_theme.cpp
    src/win/xaml/xaml_values.cpp src/win/xaml/xaml_order.cpp src/win/theme/theme_animations.cpp src/win/theme/artwork_mover.cpp src/win/theme/theme_service.cpp src/win/xaml/xaml_host.cpp src/win/xaml/xaml_chrome.cpp src/win/ui/ui_renderer.cpp src/win/ui/ui_renderer_build.cpp src/win/ui/ui_renderer_attributes.cpp src/win/ui/ui_image_load.cpp src/win/ui/ui_renderer_style.cpp src/win/ui/ui_renderer_shape.cpp src/win/ui/ui_renderer_playing.cpp src/win/ui/ui_service.cpp
    src/win/ui/ui_service_settings.cpp src/win/ui/ui_service_settings_nav.cpp src/win/ui/ui_service_settings_look.cpp src/win/ui/look_tab.cpp src/win/ui/look_scene.cpp src/win/ui/ui_service_settings_reach.cpp src/win/ui/ui_motion.cpp src/win/ui/ui_service_mods.cpp src/win/ui/ui_service_shortcut.cpp src/win/ui/ui_service_settings_io.cpp src/win/ui/ui_service_backup.cpp src/win/ui/ui_service_panels.cpp src/win/ui/ui_service_whats_new.cpp src/win/ui/ui_service_welcome.cpp src/win/ui/wide_dialog.cpp src/win/ui/whats_new_pictures.cpp src/win/ui/ui_service_pages.cpp
    src/win/ui/ui_service_page_host.cpp src/win/ui/ui_service_page_cover.cpp src/win/ui/ui_service_apple_settings.cpp
    src/win/ui/ui_service_sidebar.cpp src/win/ui/ui_service_menus.cpp src/win/ui/ui_service_playbar.cpp src/win/ui/ui_service_mark.cpp src/win/ui/ui_service_badge.cpp src/win/ui/ui_service_player.cpp src/win/ui/ui_service_mini.cpp src/win/ui/ui_service_mini_compact.cpp src/win/apple/mini_player_window.cpp src/win/artwork/artwork_motion.cpp src/win/artwork/video_frames.cpp src/win/artwork/video_rewind.cpp src/win/lyrics/lyrics_window.cpp src/win/lyrics/lyrics_overlay.cpp src/win/player/player_fill.cpp src/win/sidebar/user_order.cpp src/win/ui/ui_service_order.cpp src/win/ui/order_board.cpp
    src/win/player/apple_player.cpp src/win/player/player_backdrop.cpp src/win/apple/apple_tweak.cpp src/win/player/player_controls.cpp src/win/system/close_to_tray.cpp src/win/theme/audio_bars.cpp
    src/win/xaml/xaml_watcher.cpp src/win/ui/element_picker.cpp src/win/apple/lcd_links.cpp src/win/sidebar/list_reveal.cpp src/win/sidebar/sidebar_selection.cpp src/win/sidebar/sidebar_width.cpp src/win/sidebar/drop_highlight.cpp src/win/player/library_status.cpp src/win/sidebar/playlist_order.cpp src/win/theme/window_backdrop.cpp
    src/win/artwork/sharp_artwork.cpp src/win/theme/text_marquee.cpp src/win/theme/mix_glow.cpp src/win/sidebar/pane_hold.cpp src/win/sidebar/sidebar_hover.cpp src/win/theme/scroll_stop.cpp src/win/theme/selection_pill.cpp src/win/sidebar/sidebar_pane_dress.cpp src/win/theme/dialog_fonts.cpp
    src/win/artwork/artwork_fade.cpp src/win/artwork/artwork_large.cpp src/win/artwork/larger_cover.cpp src/win/artwork/moving_artwork.cpp src/win/artwork/fluid_background.cpp src/win/artwork/fluid_painter.cpp src/win/artwork/fluid_scene.cpp src/win/artwork/artwork_cap.cpp src/win/artwork/artwork_passthrough.cpp src/win/player/apple_properties.cpp src/win/theme/hosted_text_align.cpp src/win/lyrics/lyrics_fill.cpp src/win/lyrics/lyrics_emphasis.cpp src/win/lyrics/lyrics_model.cpp src/win/lyrics/lyrics_words.cpp src/win/lyrics/lyrics_sharp.cpp src/win/lyrics/lyrics_hover.cpp src/win/apple/album_panel.cpp src/win/apple/album_expand.cpp src/win/apple/playing_bars.cpp src/win/apple/blended_video.cpp
    src/win/apple/topbar_search.cpp src/win/theme/pane_corners.cpp src/win/theme/gradient_fit.cpp src/win/theme/own_colour.cpp
    src/win/theme/element_blur.cpp src/win/artwork/image_effects.cpp src/win/theme/glass_brush.cpp src/win/theme/gradient_brush.cpp src/win/theme/width_glide.cpp src/win/player/presence_watch.cpp)

list(APPEND AMPIFY_LAUNCHER_SOURCES
    src/launcher/launcher.cpp
    src/launcher/injection.cpp)

list(APPEND AMPIFY_SETUP_SOURCES src/setup/setup.cpp)
