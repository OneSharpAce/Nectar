# Platform-independent code. Never includes console SDK headers: it links
# only the platform interface, never a backend.

add_library(nectar_core STATIC
    src/button_code.cpp
    src/button_looks.cpp
    src/debug_overlay.cpp
    src/ease.cpp
    src/frame_clock.cpp
    src/frame_stats.cpp
    src/game_text.cpp
    src/gallery_screen.cpp
    src/girl.cpp
    src/talk.cpp
    src/location_screen.cpp
    src/mockup.cpp
    src/particles.cpp
    src/profile.cpp
    src/run.cpp
    src/scene.cpp
    src/settings.cpp
    src/sound.cpp
    src/item_bubble.cpp
    src/messages_app.cpp
    src/profile_app.cpp
    src/traits_app.cpp
    src/page_dots.cpp
    src/depth_mesh.cpp
    src/girl_depth.cpp
    src/photo_depth.cpp
    src/puzzle.cpp
    src/puzzle_view.cpp
    src/quit_menu.cpp
    src/girl_finder_app.cpp
    src/swipe.cpp
    src/settings_app.cpp
    src/title_screen.cpp
    src/save_store.cpp
    src/tween.cpp
    src/unity_random.cpp
    src/version.cpp)
target_include_directories(nectar_core PUBLIC include)
target_link_libraries(nectar_core
    PUBLIC nectar_platform_api nectar_formats nectar_save
    PRIVATE nectar_build_flags)
