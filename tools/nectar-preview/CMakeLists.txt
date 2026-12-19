add_executable(nectar-preview main.cpp)
# The preview backend instead of headless: same core, software drawing.
target_link_libraries(nectar-preview PRIVATE nectar_core nectar_platform_preview nectar_converter nectar_build_flags)
nectar_copy_runtime(nectar-preview)
