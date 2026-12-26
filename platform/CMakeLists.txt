# Shared by both games (hp1, hp2): the platform interface and its backends.
# The game's CMakeLists sets NECTAR_BACKEND (3ds | headless) and NECTAR_FLAGS
# (its build-flags target) before adding this folder.
# The platform interface (headers only) and the one backend this build uses.
# core/ sees only include/nectar/platform; backends are picked at link time.

add_library(nectar_platform_api INTERFACE)
target_include_directories(nectar_platform_api INTERFACE include)

if(NECTAR_BACKEND STREQUAL "3ds")
    add_library(nectar_platform STATIC
        backends/3ds/platform_3ds.cpp
        backends/3ds/gfx_3ds.cpp
        backends/3ds/audio_3ds.cpp
        backends/3ds/dsp_dump.cpp
        backends/common/fs_stdio.cpp)
    target_link_libraries(nectar_platform PUBLIC citro2d citro3d ctru m)
    # The quad renderer's vertex shader, embedded (nectar_shaders_shbin.h).
    ctr_add_shader_library(nectar_shaders backends/3ds/shaders/quad.v.pica)
    dkp_add_embedded_binary_library(nectar_shaders_bin nectar_shaders)
    target_link_libraries(nectar_platform PRIVATE nectar_shaders_bin)
elseif(NECTAR_BACKEND STREQUAL "headless")
    add_library(nectar_platform STATIC
        backends/headless/platform_headless.cpp
        backends/headless/gfx_headless.cpp
        backends/headless/audio_headless.cpp
        backends/common/fs_stdio.cpp)
    # The preview backend (PC tools only): headless with software drawing.
    add_library(nectar_platform_preview STATIC
        backends/headless/platform_headless.cpp
        backends/preview/gfx_preview.cpp
        backends/headless/audio_headless.cpp
        backends/common/fs_stdio.cpp)
    target_link_libraries(nectar_platform_preview PUBLIC nectar_platform_api PRIVATE rg_etc1 ${NECTAR_FLAGS})
else()
    message(FATAL_ERROR "Unknown NECTAR_BACKEND: ${NECTAR_BACKEND}")
endif()

target_link_libraries(nectar_platform PUBLIC nectar_platform_api PRIVATE ${NECTAR_FLAGS})
