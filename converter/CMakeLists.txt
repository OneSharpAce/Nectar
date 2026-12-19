# Content conversion library, built for the PC tools. Uses the STL freely
# (not core/ rules).

add_library(nectar_converter STATIC
    src/container_writer.cpp
    src/dsp_adpcm.cpp
    src/derived_art.cpp
    src/game_text.cpp
    src/image.cpp
    src/packer.cpp
    src/png.cpp
    src/scene_convert.cpp
    src/sound_convert.cpp
    src/texture_mod.cpp
    src/texture_encode.cpp
    src/unity_assets.cpp
    src/unity_file.cpp
    src/unity_scene.cpp
    src/unity_script.cpp
    src/voice_edits.cpp)
target_include_directories(nectar_converter PUBLIC include)
target_link_libraries(nectar_converter PUBLIC nectar_formats PRIVATE rg_etc1 stb_image stb_vorbis nectar_build_flags)
