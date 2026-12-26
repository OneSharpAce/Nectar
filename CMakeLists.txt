cmake_minimum_required(VERSION 3.20)

project(Nectar VERSION 1.0.7 LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# Platform selection
# ---------------------------------------------------------------------------
if(CMAKE_SYSTEM_NAME STREQUAL "Nintendo3DS")
    set(nectar_default_platform "3ds")
else()
    set(nectar_default_platform "headless")
endif()

set(NECTAR_PLATFORM "${nectar_default_platform}" CACHE STRING "Backend to build: 3ds | headless")
set_property(CACHE NECTAR_PLATFORM PROPERTY STRINGS 3ds headless)

if(NECTAR_PLATFORM STREQUAL "3ds" AND NOT CMAKE_SYSTEM_NAME STREQUAL "Nintendo3DS")
    message(FATAL_ERROR "NECTAR_PLATFORM=3ds needs the devkitPro 3DS toolchain (use the 3ds-* presets)")
endif()

if(NECTAR_PLATFORM STREQUAL "headless")
    set(nectar_default_tests ON)
else()
    set(nectar_default_tests OFF)
endif()
option(NECTAR_BUILD_TESTS "Build the host unit tests" ${nectar_default_tests})

# A build for players (tools/build.ps1 3ds -Ship; tools/make-release.ps1):
# no cheats or hidden menus, no debug hooks, no way back to the title (the
# PC's window just closes). Test builds keep them.
option(NECTAR_SHIP "The players' build (today the same code as release: nothing reads NECTAR_SHIP yet)" OFF)
if(NECTAR_SHIP)
    add_compile_definitions(NECTAR_SHIP=1)
endif()

# ---------------------------------------------------------------------------
# Language and flags shared by every Nectar target
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON) # gnu++17

add_library(nectar_build_flags INTERFACE)
target_compile_options(nectar_build_flags INTERFACE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
    -Wall -Wextra)

# Release stage after the version ("alpha", "beta", "rc", or empty).
set(NECTAR_VERSION_STAGE "")
if(NECTAR_VERSION_STAGE)
    set(NECTAR_VERSION_FULL "${PROJECT_VERSION}-${NECTAR_VERSION_STAGE}")
else()
    set(NECTAR_VERSION_FULL "${PROJECT_VERSION}")
endif()
target_compile_definitions(nectar_build_flags INTERFACE
    NECTAR_VERSION_STRING="${NECTAR_VERSION_FULL}")

# PC (MinGW): copy the C++ and thread runtime DLLs next to each executable,
# so the tools run from any terminal without MinGW's folder on PATH (the
# converter uses threads). Fully static linking doesn't work with this
# toolchain: its static winpthread expects another C runtime.
function(nectar_copy_runtime target)
    if(MINGW)
        get_filename_component(mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${mingw_bin}/libgcc_s_seh-1.dll" "${mingw_bin}/libstdc++-6.dll"
                "${mingw_bin}/libwinpthread-1.dll" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
# The code both games share (the platform layer, the vendored libraries): in
# the combined repo ../shared; in GitHub's copy (tools/export-github.py) beside
# this file.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/CMakeLists.txt")
    set(NECTAR_SHARED "${CMAKE_CURRENT_SOURCE_DIR}")
else()
    set(NECTAR_SHARED "${CMAKE_CURRENT_SOURCE_DIR}/../shared")
endif()
set(NECTAR_BACKEND "${NECTAR_PLATFORM}")
set(NECTAR_FLAGS nectar_build_flags)

add_subdirectory(formats)    # file format structs + layout parser (shared)
add_subdirectory(save)       # the PC save files: BinaryFormatter reader/writer (shared)
if(NOT NECTAR_PLATFORM STREQUAL "3ds")
    if(NOT TARGET rg_etc1) # (the combined repo's top CMakeLists adds shared/ once, for both games)
        add_subdirectory(${NECTAR_SHARED}/third_party/rg_etc1 third_party/rg_etc1)  # ETC1 encoder/decoder (vendored; PC tools)
        add_subdirectory(${NECTAR_SHARED}/third_party/stb third_party/stb)          # JPEG/PNG reading (vendored; PC tools)
    endif()
endif()
if(NOT TARGET nectar_platform)
    add_subdirectory(${NECTAR_SHARED}/platform platform) # interface + the selected backend (shared)
endif()
add_subdirectory(core)       # platform-independent code
add_subdirectory(app)        # the executable (and .3dsx on 3DS)

if(NOT NECTAR_PLATFORM STREQUAL "3ds")
    add_subdirectory(converter)            # content conversion (PC only)
    add_subdirectory(tools/nectar-convert) # PC converter
    add_subdirectory(tools/nectar-preview) # PNG previews of both screens
    add_subdirectory(tools/ease-dump)      # easing values, for tools/verify-t4.py
    add_subdirectory(tools/nectar-save)    # PC save dump and round-trip check
endif()

if(NECTAR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
