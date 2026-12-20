add_executable(nectar-convert main.cpp)
target_link_libraries(nectar-convert PRIVATE nectar_converter nectar_save nectar_build_flags)
nectar_copy_runtime(nectar-convert)
