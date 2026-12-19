add_executable(nectar-save main.cpp)
target_link_libraries(nectar-save PRIVATE nectar_save nectar_build_flags)
nectar_copy_runtime(nectar-save)
